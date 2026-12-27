#include "online.h"

// Xbox LIVE is gone, but the game still has all of its side of it: menus, lobby and how two consoles keep a fight in step. This file answers the calls
// that went to Xbox LIVE. Who creates a match is found on the same network, or at the address in the settings. All packets of the game go over one UDP
// port of our own, and through the one who created the match, so only that player needs an open port.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using Address = int;
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define closesocket close
using Address = socklen_t;
#endif

#include <rex/logging/log_category.h>

#include "mods.h"
#include "online_packets.h"
#include "pc_menu.h"
#include "tag_team.h"

namespace {

using namespace online;
using Clock = std::chrono::steady_clock;
constexpr uint32_t kBusy = 997, kTooSmall = 122, kFailed = 1627;

std::mutex lock;
int line = -1;               // our UDP port
uint32_t own_address = 0;    // 10.x.y.z, from the player's number
uint64_t own_number = 0;     // the XUID
Match match;                 // the one we are in
bool in_match = false, made_it = false, running = false;
uint32_t places = 0, places_private = 0;
std::vector<uint64_t> others;  // the numbers of the players from other PCs
std::map<uint32_t, uint32_t> contexts;
std::map<uint32_t, std::array<uint8_t, 16>> properties;
std::map<uint32_t, sockaddr_in> ways;                    // where packets for a player go
std::vector<std::pair<Match, sockaddr_in>> found;        // since the last search began
struct Search {
    uint32_t results = 0, room = 0, most = 0, overlapped = 0;
    std::map<uint32_t, uint32_t> wanted;
    Clock::time_point end, again;
} search;
std::map<uint32_t, std::pair<uint16_t, uint16_t>> sockets;  // of the game: its port, and the port it has on this PC
struct Door { int socket; uint16_t port; };
std::map<std::pair<uint32_t, uint16_t>, Door> doors;     // one for each player and port: the game's sockets get their packets from there
std::map<uint32_t, uint32_t> receives;  // running ones of the game: where the sender's address goes
uint8_t* game_memory = nullptr;

sockaddr_in place(uint32_t ip, uint16_t port) {
    sockaddr_in at{};
    at.sin_family = AF_INET, at.sin_port = htons(port), at.sin_addr.s_addr = htonl(ip);
    return at;
}
int open_socket(uint32_t ip, uint16_t port) {
    const int made = int(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    const sockaddr_in at = place(ip, port);
    if (made >= 0 && bind(made, reinterpret_cast<const sockaddr*>(&at), sizeof(at)) == 0) return made;
    if (made >= 0) closesocket(made);
    return -1;
}
uint16_t port_of(int socket) {
    sockaddr_in at{};
    Address size = sizeof(at);
    return getsockname(socket, reinterpret_cast<sockaddr*>(&at), &size) == 0 ? ntohs(at.sin_port) : 0;
}
void send_to(int from, const void* data, size_t size, const sockaddr_in& to) {
    sendto(from, static_cast<const char*>(data), int(size), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

Head head(Kind kind, uint32_t to) {
    Head made{kind, 0, 0, own_address, to};
    std::copy_n(match.info.begin() + kKey, made.match.size(), made.match.begin());
    return made;
}

uint32_t own_mods() {
    static const uint32_t mark = mods_mark(GetModloader());
    return mark;
}

void tell_match(const sockaddr_in& to) {
    match.mods = own_mods();
    Writer writer;
    write(writer, head(kFound, 0)), write(writer, match);
    if (writer.out.size() <= kPacket) send_to(line, writer.out.data(), writer.out.size(), to);
}

void hear_match(const Reader& reader, const sockaddr_in& from) {
    std::optional<Match> other = read_match(reader);
    if (!other || other->host() == own_address || found.size() >= 32) return;
    for (const auto& [known, way] : found) if (known.info == other->info) return;
    found.emplace_back(std::move(*other), from);
}

// A packet for a socket of the game. It comes out of a door of its own for every sender, by which the sender's address is found again.
void hand_over(uint32_t from, uint16_t from_port, uint16_t to_port, const uint8_t* data, size_t size) {
    uint16_t real = 0;
    for (const auto& [handle, ports] : sockets) if (ports.first == to_port) real = ports.second;
    if (!real) return;
    auto door = doors.find({from, from_port});
    if (door == doors.end()) {
        const int made = doors.size() < 64 ? open_socket(INADDR_LOOPBACK, 0) : -1;
        if (made < 0) return;
        door = doors.insert({{from, from_port}, {made, port_of(made)}}).first;
    }
    send_to(door->second.socket, data, size, place(INADDR_LOOPBACK, real));
}

void look_around() {  // asks who has a match. As long as the longest answer, so that nobody can use us to flood others
    search.again = Clock::now() + std::chrono::milliseconds(400);
    Writer writer;
    write(writer, head(kFind, 0)), writer.out.resize(kPacket);
    const std::vector<uint8_t>& ask = writer.out;
    send_to(line, ask.data(), ask.size(), place(INADDR_BROADCAST, OnlinePort()));
    send_to(line, ask.data(), ask.size(), place(INADDR_LOOPBACK, OnlinePort()));
    std::string name = OnlineAddress(), port = std::to_string(OnlinePort());
    if (name.empty()) return;
    if (const size_t colon = name.rfind(':'); colon != std::string::npos) port = name.substr(colon + 1), name.resize(colon);
    std::thread([name, port, ask] {  // finding the address of a name can take seconds
        addrinfo wish{}, *list = nullptr;
        wish.ai_family = AF_INET, wish.ai_socktype = SOCK_DGRAM;
        if (getaddrinfo(name.c_str(), port.c_str(), &wish, &list) || !list) return;
        send_to(line, ask.data(), ask.size(), *reinterpret_cast<const sockaddr_in*>(list->ai_addr));
        freeaddrinfo(list);
    }).detach();
}

void finish_search() {
    const Memory memory{game_memory};
    constexpr uint32_t kEach = 92;
    bool others_mods = false;
    uint32_t count = 0, first = search.results + 8, more = first + search.most * kEach;
    const uint32_t end = search.results + search.room;
    for (const auto& [other, way] : found) {
        const auto& all = other.contexts;
        const bool same = std::all_of(search.wanted.begin(), search.wanted.end(), [&](const auto& one) { const auto it = all.find(one.first); return it == all.end() || it->second == one.second; });
        const uint32_t size = uint32_t(all.size() * 8 + other.properties.size() * 24);
        if (!same || !(other.open + other.open_private) || count == search.most || more + size > end) continue;
        if (other.mods != own_mods()) {
            others_mods = true;
            continue;
        }
        const uint32_t at = first + count++ * kEach;
        std::memcpy(game_memory + at, other.info.data(), kInfo);
        uint32_t next = at + kInfo;
        const uint32_t list = more, list_two = more + uint32_t(other.properties.size() * 24);
        for (const uint32_t value : {other.open, other.open_private, other.filled, other.filled_private, uint32_t(other.properties.size()), uint32_t(all.size()), list, list_two}) memory.set(next, value), next += 4;
        for (const auto& [id, value] : other.properties) memory.set(more, id), memory.set(more + 4, 0), std::memcpy(game_memory + more + 8, value.data(), 16), more += 24;
        for (const auto& [id, value] : all) memory.set(more, id), memory.set(more + 4, value), more += 8;
        ways[other.host()] = way;
    }
    memory.set(search.results, count), memory.set(search.results + 4, first);
    memory.set(search.overlapped + 4, 0), memory.set(search.overlapped + 24, 0);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    memory.set(search.overlapped, 0);
    search.overlapped = 0;
    REXLOG_INFO("online: {} matches answered, {} of them fit", found.size(), count);
    if (others_mods && !count) std::thread(TellPlayer, "A match was found, but the player there has other mods. Both of you need the same ones.").detach();
}

void listen() {
    (void)own_mods();  // reads files, so before anybody waits for it
    std::vector<uint8_t> packet(65536);
    for (;;) {
        sockaddr_in from{};
        Address size = sizeof(from);
        const int got = int(recvfrom(line, reinterpret_cast<char*>(packet.data()), int(packet.size()), 0, reinterpret_cast<sockaddr*>(&from), &size));
        const std::lock_guard guard(lock);
        if (search.overlapped && Clock::now() >= search.end) finish_search();
        else if (search.overlapped && Clock::now() >= search.again) look_around();  // a packet can get lost
        if (got <= 0) continue;
        Reader rest{packet.data(), size_t(got)};
        const auto start = read_head(rest);
        if (!start || start->from == own_address) continue;
        if (start->kind == kFind && got == int(kPacket)) {
            if (in_match && made_it && !running) tell_match(from);
        } else if (start->kind == kFound) {
            if (search.overlapped) hear_match(rest, from);
        } else if (start->kind == kData && in_match && start->match == head(kData, 0).match) {
            if (ways.size() < 32 || ways.contains(start->from)) ways[start->from] = from;
            if (start->to == own_address) hand_over(start->from, start->from_port, start->to_port, rest.at, rest.left);
            else if (const auto way = ways.find(start->to); made_it && way != ways.end()) send_to(line, packet.data(), size_t(got), way->second);
        }
    }
}

// Where the game sends something: (its socket, to whom, what). Its own sending then goes to our port, which throws it away: so all that the game
// expects of it still happens.
void send_out(const Memory& memory, uint32_t socket, uint32_t to, const std::vector<uint8_t>& data) {
    const std::lock_guard guard(lock);
    const auto from = sockets.find(socket);
    const uint32_t target = memory.get(to + 4);
    Head start = head(kData, target);
    if (from != sockets.end() && in_match) {
        start.from_port = from->second.first, start.to_port = memory.get16(to + 2);
        auto way = ways.find(target);
        if (way == ways.end() && !made_it) way = ways.find(match.host());
        if (way != ways.end()) {
            Writer writer;
            write(writer, start), writer.bytes(data.data(), data.size());
            send_to(line, writer.out.data(), writer.out.size(), way->second);
        }
    }
    memory.set(to + 4, INADDR_LOOPBACK), memory.set16(to + 2, port_of(line));
}

// The address of a sender, as the game gets it: from the door back to the player.
void true_sender(const Memory& memory, uint32_t from) {
    if (!from || memory.get(from + 4) != INADDR_LOOPBACK) return;
    for (const auto& [who, door] : doors) if (door.port == memory.get16(from + 2)) return memory.set(from + 4, who.first), memory.set16(from + 2, who.second);
}

void write_address(const Memory& memory, uint32_t at, uint32_t address) {  // XNADDR
    std::memset(memory.base + at, 0, 36);
    memory.set(at, address), memory.set(at + 4, address), memory.set16(at + 8, 3074);
    const uint8_t card[6] = {0x02, 0x52, 0x42, uint8_t(address >> 16), uint8_t(address >> 8), uint8_t(address)};
    std::memcpy(memory.base + at + 10, card, 6), std::memcpy(memory.base + at + 16, card, 6);
}

void start_up() {
    static std::once_flag once;
    std::call_once(once, [] {
#ifdef _WIN32
        WSADATA data;
        (void)WSAStartup(MAKEWORD(2, 2), &data);
#endif
        std::random_device chance;
        own_number = 0x0009000000000000 | uint64_t(chance() & 0xFFFF) << 32 | chance();  // another one at each start: two PCs may have copies of one folder
        own_address = 10u << 24 | uint32_t(own_number & 0xFFFFFF);
        line = open_socket(INADDR_ANY, OnlinePort());
        if (line < 0) {
            REXLOG_WARN("online: UDP port {} is taken by another program. Only joining a match works now", OnlinePort());
            line = open_socket(INADDR_ANY, 0);
        }
        if (line < 0) return;
        const int yes = 1;
        setsockopt(line, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof(yes));
#ifdef _WIN32
        const DWORD wait = 50;
#else
        const timeval wait{0, 50000};
#endif
        setsockopt(line, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&wait), sizeof(wait));
        std::thread(listen).detach();
    });
}
bool is_on() {
    static const bool on = Online() && (start_up(), line >= 0);  // from the start to the end: the game would mix up both kinds of answers
    return on;
}

// ---- What the game asks. Without the setting each call goes to the SDK, which says that there is no network.
#define ASK(name, address)                                 \
    void name(PPCContext& __restrict ctx, uint8_t* base);  \
    Hook ask_##name{0x##address, name};                    \
    void name(PPCContext& __restrict ctx, uint8_t* base)
#define OR_GAME(name) if (!is_on()) return ask_##name.game(ctx, base); const Memory memory{base}

ASK(SignedIn, 823EEE98) {  // (player)
    OR_GAME(SignedIn);
    ctx.r3.u64 = ctx.r3.u32 == 0 ? 2 : 0;
}
ASK(MayDo, 823EEEA8) {  // (player, what, answer)
    OR_GAME(MayDo);
    memory.set(ctx.r5.u32, 1), ctx.r3.u64 = 0;
}
ASK(WhoIs, 823F02B0) {  // (player, how, XUSER_SIGNIN_INFO)
    OR_GAME(WhoIs);
    const uint32_t info = ctx.r5.u32;
    ask_WhoIs.game(ctx, base);
    if (ctx.r3.u32) return;
    memory.set(info, uint32_t(own_number >> 32)), memory.set(info + 4, uint32_t(own_number)), memory.set(info + 8, 1), memory.set(info + 12, 2);
    std::snprintf(reinterpret_cast<char*>(base + info + 24), 16, "%s", OnlineName().c_str());
}
ASK(NameOf, 823EEE90) {  // (player, text, its size)
    OR_GAME(NameOf);
    if (ctx.r3.u32) return ask_NameOf.game(ctx, base);
    std::snprintf(reinterpret_cast<char*>(base + ctx.r4.u32), std::min(ctx.r5.u32, 16u), "%s", OnlineName().c_str());
    ctx.r3.u64 = 0;
}
ASK(NumberOf, 823EF0F8) {  // (player, XUID)
    OR_GAME(NumberOf);
    if (ctx.r3.u32) return ask_NumberOf.game(ctx, base);
    memory.set(ctx.r4.u32, uint32_t(own_number >> 32)), memory.set(ctx.r4.u32 + 4, uint32_t(own_number));
    ctx.r3.u64 = 0;
}
ASK(PluggedIn, 823F6570) {
    OR_GAME(PluggedIn);
    ctx.r3.u64 = 0x0B;  // yes, with 100 megabits, both ways at once
}
ASK(ChanceBytes, 823F6448) {  // (to, how many)
    OR_GAME(ChanceBytes);
    static std::random_device chance;
    for (uint32_t i = 0; i < ctx.r4.u32; i++) base[ctx.r3.u32 + i] = uint8_t(chance());
    ctx.r3.u64 = 0;
}
ASK(OwnAddress, 823F6560) {  // (XNADDR)
    OR_GAME(OwnAddress);
    write_address(memory, ctx.r3.u32, own_address);
    ctx.r3.u64 = 0xEA;  // online, by cable, with a router
}
ASK(ToShort, 823F6458) {  // (XNADDR, match, IP address)
    OR_GAME(ToShort);
    memory.set(ctx.r5.u32, memory.get(ctx.r3.u32)), ctx.r3.u64 = 0;
}
ASK(ToLong, 823F6470) {  // (IP address, XNADDR, match)
    OR_GAME(ToLong);
    const std::lock_guard guard(lock);
    if (ctx.r4.u32) write_address(memory, ctx.r4.u32, ctx.r3.u32);
    if (ctx.r5.u32) std::memcpy(base + ctx.r5.u32, match.info.data(), 8);
    ctx.r3.u64 = 0;
}
ASK(MachineOf, 823F6488) {  // (XNADDR, number)
    OR_GAME(MachineOf);
    memory.set(ctx.r4.u32, 0xFA000000), memory.set(ctx.r4.u32 + 4, memory.get(ctx.r3.u32)), ctx.r3.u64 = 0;
}
ASK(Connect, 823F6498) {
    OR_GAME(Connect);
    ctx.r3.u64 = 0;
}
ASK(Connected, 823F64A8) {
    OR_GAME(Connected);
    ctx.r3.u64 = 2;
}

ASK(SetContext, 823EED38) {  // (player, which, value, overlapped)
    if (is_on()) {
        const std::lock_guard guard(lock);
        contexts[ctx.r4.u32] = ctx.r5.u32;
        if (in_match && made_it) match.contexts = contexts;
    }
    ask_SetContext.game(ctx, base);
}
ASK(SetProperty, 823EEDD0) {  // (player, which, size, value, overlapped)
    if (is_on()) {
        const std::lock_guard guard(lock);
        std::array<uint8_t, 16> value{};
        value[0] = uint8_t(ctx.r4.u32 >> 28);  // its kind
        if (value[0] != 4 && value[0] != 6) std::memcpy(value.data() + 8, base + ctx.r6.u32, std::min(ctx.r5.u32, 8u));  // no texts
        properties[ctx.r4.u32] = value;
        if (in_match && made_it) match.properties = properties;
    }
    ask_SetProperty.game(ctx, base);
}

ASK(Create, 82451C10) {  // (how, player, places, private places, nonce, XSESSION_INFO, overlapped, handle)
    if (is_on()) {
        const Memory memory{base};
        const std::lock_guard guard(lock);
        const uint32_t info = ctx.r8.u32, nonce = ctx.r7.u32;
        made_it = ctx.r3.u32 & 1, running = false, places = ctx.r5.u32, places_private = ctx.r6.u32;
        static std::random_device chance;
        if (made_it) {
            for (uint32_t i = 0; i < kInfo; i++) base[info + i] = uint8_t(chance());
            base[info] = 0x80, base[info + 5] = uint8_t(own_address >> 16), base[info + 6] = uint8_t(own_address >> 8), base[info + 7] = uint8_t(own_address);
            write_address(memory, info + 8, own_address);
            for (uint32_t i = 0; i < 8; i++) base[nonce + i] = uint8_t(chance());
        }
        match = {};
        std::memcpy(match.info.data(), base + info, kInfo);
        match.contexts = contexts, match.properties = properties, match.open = places, match.open_private = places_private;
        in_match = true, others.clear();
        // Nothing of earlier matches stays, but the way to whoever made this one.
        std::erase_if(ways, [](const auto& way) { return made_it || way.first != match.host(); });
        for (const auto& [who, door] : doors) closesocket(door.socket);
        doors.clear();
    }
    ask_Create.game(ctx, base);
}
void places_change(int change) {
    const std::lock_guard guard(lock);
    match.filled = uint32_t(std::max(0, int(match.filled) + change));
    match.open = places + places_private > match.filled ? places + places_private - match.filled : 0, match.open_private = 0;
}
#define TOLD(name, address, what) ASK(name, address) { if (is_on()) { what; } ask_##name.game(ctx, base); }
void others_change(const PPCContext& ctx, uint8_t* base, bool come) {  // (match, how many, their numbers)
    places_change(come ? int(ctx.r4.u32) : -int(ctx.r4.u32));
    const Memory memory{base};
    const std::lock_guard guard(lock);
    for (uint32_t i = 0; i < std::min(ctx.r4.u32, 16u); i++) {
        const uint64_t number = uint64_t(memory.get(ctx.r5.u32 + i * 8)) << 32 | memory.get(ctx.r5.u32 + i * 8 + 4);
        std::erase(others, number);
        if (come) others.push_back(number);
    }
}
TOLD(JoinHere, 82451E70, places_change(int(ctx.r4.u32)))
TOLD(JoinThere, 82451F20, others_change(ctx, base, true))
TOLD(LeaveHere, 82451FD0, places_change(-int(ctx.r4.u32)))
TOLD(LeaveThere, 82452078, others_change(ctx, base, false))
ASK(Register, 82452120) {  // before a ranked fight: (match, how, nonce, room, who takes part, overlapped)
    OR_GAME(Register);
    const uint32_t to = ctx.r7.u32, room = to ? memory.get(ctx.r6.u32) : 0;
    ask_Register.game(ctx, base);
    if (ctx.r3.u32 != 0 && ctx.r3.u32 != kBusy) return;
    const std::lock_guard guard(lock);
    std::vector<uint64_t> all = others;
    all.push_back(own_number);
    constexpr uint32_t kEach = 24;
    if (room < 8 + all.size() * (kEach + 8)) return;
    memory.set(to, uint32_t(all.size())), memory.set(to + 4, to + 8);
    for (uint32_t i = 0; i < all.size(); i++) {
        const uint32_t at = to + 8 + i * kEach, number = to + 8 + uint32_t(all.size()) * kEach + i * 8;
        memory.set(at, 0xFA000000), memory.set(at + 4, 10u << 24 | uint32_t(all[i] & 0xFFFFFF)), memory.set(at + 8, 1), memory.set(at + 12, 1), memory.set(at + 16, number);
        memory.set(number, uint32_t(all[i] >> 32)), memory.set(number + 4, uint32_t(all[i]));
    }
}
TOLD(Begin, 82452200, { const std::lock_guard guard(lock); running = true; })
TOLD(End, 824522A0, { const std::lock_guard guard(lock); running = false; })
TOLD(Leave, 82451DC0, { const std::lock_guard guard(lock); in_match = false; })

ASK(Look, 82452350) {  // (query, player, most, players, properties, contexts, the two lists, room, results, overlapped)
    OR_GAME(Look);
    const uint32_t most = ctx.r5.u32, room = memory.get(ctx.r1.u32 + 84), results = memory.get(ctx.r1.u32 + 92), overlapped = memory.get(ctx.r1.u32 + 100);
    if (!results || !overlapped) return ask_Look.game(ctx, base);  // only asks for the size
    const std::lock_guard guard(lock);
    game_memory = base, found.clear();
    search = {results, memory.get(room), most, overlapped, {}, Clock::now() + std::chrono::milliseconds(1200), {}};
    for (uint32_t i = 0; i < ctx.r8.u32; i++) search.wanted[memory.get(ctx.r10.u32 + i * 8)] = memory.get(ctx.r10.u32 + i * 8 + 4);
    memory.set(overlapped, kBusy);
    look_around();
    ctx.r3.u64 = kBusy;
}

ASK(LetKnow, 823F64B8) {  // (match, data, size, bits a second, what)
    OR_GAME(LetKnow);
    const std::lock_guard guard(lock);
    if ((ctx.r7.u32 & 4) && ctx.r4.u32 && ctx.r5.u32 <= 512) match.word.assign(base + ctx.r4.u32, base + ctx.r4.u32 + ctx.r5.u32);
    ctx.r3.u64 = 0;
}
// How good the way to each match is: (how many, addresses, matches ...). An answer that every one of them is near: whoever is far shows in the fight.
constexpr uint32_t kMostAsked = 16, kWord = 512;
uint32_t quality = 0;
ASK(Quality, 823F64D8) {
    OR_GAME(Quality);
    const uint32_t count = std::min(ctx.r3.u32, kMostAsked), list = ctx.r5.u32, to = memory.get(ctx.r1.u32 + 108);
    if (!quality) quality = TakeMemory(ctx, base, 8 + kMostAsked * (24 + kWord));
    if (!quality) return void(ctx.r3.u64 = 0x2747);  // no room
    const std::lock_guard guard(lock);
    std::memset(base + quality, 0, 8 + kMostAsked * 24);
    memory.set(quality, count);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t at = quality + 8 + i * 24, word = quality + 8 + kMostAsked * 24 + i * kWord, number = memory.get(list + i * 4);
        base[at] = 1 | 2;  // done, and it answered
        memory.set16(at + 2, 4), memory.set16(at + 4, 4), memory.set16(at + 12, 20), memory.set16(at + 14, 20), memory.set(at + 16, 10'000'000), memory.set(at + 20, 10'000'000);
        for (const auto& [other, way] : found) {
            if (std::memcmp(base + number, other.info.data(), 8) || other.word.empty() || other.word.size() > kWord) continue;
            std::memcpy(base + word, other.word.data(), other.word.size());
            base[at] |= 8, memory.set16(at + 6, uint16_t(other.word.size())), memory.set(at + 8, word);
        }
    }
    memory.set(to, quality), ctx.r3.u64 = 0;
}
ASK(EndQuality, 823F6550) {
    if (ctx.r3.u32 != quality || !quality) return ask_EndQuality.game(ctx, base);
    ctx.r3.u64 = 0;
}

ASK(Bind, 823F6680) {  // (socket, address, size)
    OR_GAME(Bind);
    const uint32_t socket = ctx.r3.u32, to = ctx.r4.u32;
    const uint16_t port = memory.get16(to + 2);
    const PPCContext own = ctx;
    memory.set(to + 4, INADDR_LOOPBACK);
    static uint16_t next = uint16_t(20000 + std::random_device{}() % 20000);
    for (int tries = 0; tries < 50; tries++) {
        const uint16_t real = next++;
        memory.set16(to + 2, real), ctx = own;
        ask_Bind.game(ctx, base);
        if (ctx.r3.u32) continue;
        const std::lock_guard guard(lock);
        sockets[socket] = {port, real};
        break;
    }
    memory.set(to + 4, 0), memory.set16(to + 2, port);
}
ASK(CloseSocket, 823F6658) {  // (socket)
    if (is_on()) { const std::lock_guard guard(lock); sockets.erase(ctx.r3.u32); }
    ask_CloseSocket.game(ctx, base);
}
ASK(Send, 823F6750) {  // (socket, data, size, how, to, its size)
    OR_GAME(Send);
    const uint32_t to = ctx.r7.u32;
    std::array<uint8_t, 16> before;
    std::memcpy(before.data(), base + to, 16);
    send_out(memory, ctx.r3.u32, to, {base + ctx.r4.u32, base + ctx.r4.u32 + ctx.r5.u32});
    ask_Send.game(ctx, base);
    std::memcpy(base + to, before.data(), 16);
}
ASK(SendParts, 823F6770) {  // (socket, parts, how many, sent, how, to, its size, overlapped)
    OR_GAME(SendParts);
    const uint32_t to = ctx.r8.u32;
    std::vector<uint8_t> data;
    for (uint32_t i = 0; i < ctx.r5.u32; i++) {
        const uint32_t size = memory.get(ctx.r4.u32 + i * 8), at = memory.get(ctx.r4.u32 + i * 8 + 4);
        data.insert(data.end(), base + at, base + at + size);
    }
    std::array<uint8_t, 16> before;
    std::memcpy(before.data(), base + to, 16);
    send_out(memory, ctx.r3.u32, to, data);
    ask_SendParts.game(ctx, base);
    std::memcpy(base + to, before.data(), 16);
}
ASK(Receive, 823F66D8) {  // (socket, data, size, how, from, its size)
    OR_GAME(Receive);
    const uint32_t from = ctx.r7.u32;
    ask_Receive.game(ctx, base);
    if (ctx.r3.s32 < 0) return;
    const std::lock_guard guard(lock);
    true_sender(memory, from);
}
thread_local bool still_waits = false;
ASK(LastError, 823F67C8) {
    if (!std::exchange(still_waits, false)) return ask_LastError.game(ctx, base);
    ctx.r3.u64 = kBusy;
}
ASK(StartReceive, 823F66F8) {  // (socket, parts, how many, got, how, from, its size, overlapped)
    OR_GAME(StartReceive);
    const uint32_t from = ctx.r8.u32, overlapped = ctx.r10.u32;
    {
        const std::lock_guard guard(lock);
        receives[overlapped] = from;
    }
    constexpr uint32_t kNotYet = 996;
    if (memory.get(overlapped) == kNotYet) {  // the game asks twice at its start. The console did not mind, the SDK would call it a mistake
        still_waits = true;
        return void(ctx.r3.s64 = -1);
    }
    ask_StartReceive.game(ctx, base);
    if (ctx.r3.u32) return;
    const std::lock_guard guard(lock);
    true_sender(memory, from);
}
ASK(EndReceive, 823F66B8) {  // (socket, overlapped, got, wait, how)
    OR_GAME(EndReceive);
    const uint32_t overlapped = ctx.r4.u32;
    ask_EndReceive.game(ctx, base);
    if (!ctx.r3.u32) return;
    const std::lock_guard guard(lock);
    if (const auto it = receives.find(overlapped); it != receives.end()) true_sender(memory, it->second);
}
// After 10 seconds without news, or 12 without the keys of the other player in a fight, the game says that the opponent has left. It counts ticks for that. A busy PC
// that loads a stage can be silent for longer, so it takes 30 seconds by the clock. (where it counts, how many are too many)
void wait_longer(const Memory& memory, uint32_t ticks, uint32_t most) {
    static std::map<uint32_t, Clock::time_point> last_news;  // only the game's main thread comes here
    auto& news = last_news[ticks];
    if (memory.get(ticks) <= 1) news = Clock::now();  // the tick with news can count too
    else if (memory.get(ticks) >= most && Clock::now() - news < std::chrono::seconds(30)) memory.set(ticks, most - 1);
}
ASK(Hear, 82397648) {  // once a tick for every player at another PC: (connection)
    OR_GAME(Hear);
    wait_longer(memory, ctx.r3.u32 + 1508, 600);
    ask_Hear.game(ctx, base);
}
ASK(WaitForKeys, 82388498) {  // once a tick in a fight: (what is waited for)
    OR_GAME(WaitForKeys);
    wait_longer(memory, ctx.r3.u32 + 28, 720);
    ask_WaitForKeys.game(ctx, base);
}
ASK(SetLinks, 82452DA0) {  // when the game sets up its connections: (all links, player, which setting, its value, size)
    OR_GAME(SetLinks);
    // 9: how often a packet is repeated without an answer before a connection is closed (8 is the same while connecting). The game's 20 are over after 13 seconds,
    // before the 30 of wait_longer.
    if (ctx.r5.u32 == 9) memory.set(ctx.r6.u32, 100);
    ask_SetLinks.game(ctx, base);
}

Hook* const all[] = {&ask_SignedIn, &ask_MayDo, &ask_WhoIs, &ask_NameOf, &ask_NumberOf, &ask_PluggedIn, &ask_ChanceBytes, &ask_OwnAddress, &ask_ToShort, &ask_ToLong, &ask_MachineOf, &ask_Connect, &ask_Connected,
                     &ask_SetContext, &ask_SetProperty, &ask_Create, &ask_JoinHere, &ask_JoinThere, &ask_LeaveHere, &ask_LeaveThere, &ask_Register, &ask_Begin, &ask_End, &ask_Leave, &ask_Look, &ask_LetKnow, &ask_Quality,
                     &ask_EndQuality, &ask_Bind, &ask_CloseSocket, &ask_Send, &ask_SendParts, &ask_Receive, &ask_StartReceive, &ask_LastError, &ask_EndReceive, &ask_Hear, &ask_WaitForKeys, &ask_SetLinks};

}  // namespace

std::span<Hook* const> OnlineHooks() { return all; }
