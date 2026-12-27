#pragma once
// Tag Team: in Team Battle the partners of both sides fight at the same time.
#include <span>
#include <string>

#include "hook.h"

std::span<Hook* const> TagTeamHooks();

// While it lives the game sees this fighter and the one it fights in the places of their sides.
class Duel {
public:
    Duel(const Memory& memory, uint32_t fighter);
    explicit Duel(const Memory& memory);  // both sides' own fighters
    ~Duel();
    Duel(const Duel&) = delete;

private:
    const Memory memory_;
    int before_[2];
    bool on_;
};

// Who is in the place of a side now: 0 and 1 are the sides' own fighters, partners have the numbers after them. Without Tag Team it is the side.
constexpr uint32_t kMostFighters = 100;
uint32_t InPlace(uint32_t side);
// Whether the one in the place of this side fights the one in the other place.
bool FightsOther(uint32_t side);

// The fighter that a camera follows, or 0.
uint32_t CameraFighter(const Memory& memory, uint32_t camera);

// The name, picture and attacks of a fighter are about to be shown: (what of, its files). True if it is a partner, whose turn comes later.
bool KeepNames(const Memory& memory, uint32_t object, uint32_t entry);
void ShowNames(const PPCContext& ctx, uint8_t* base, uint32_t object, uint32_t entry);  // in hooks.cpp
// The game's small heap, or the main one when that is full. Both in hooks.cpp.
uint32_t TakeMemory(const PPCContext& ctx, uint8_t* base, uint32_t size);
void GiveBack(const PPCContext& ctx, uint8_t* base, uint32_t object);

// Memory for the processor while a crowd is made, 0 at all other times. A block of it says kFromCrowd as its second word, and is not given back.
constexpr uint32_t kFromCrowd = 4;
uint32_t CrowdMemory(const PPCContext& ctx, uint8_t* base, uint32_t size);

// This effect was just made, without the game's own way to it: it belongs to the two who fight now.
void RememberEffect(uint32_t number);

// The name of a character, for its health bar: (its number, name).
void NameFighter(uint32_t character, std::string name);

// From now on the game takes files that lie here for some of the graphics card's, of kind 2 or 3. In hooks.cpp.
void WidenHeap(const Memory& memory, uint32_t kind, uint32_t start, uint32_t size);
