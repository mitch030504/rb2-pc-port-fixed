#include "own_clips.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "little_reader.h"
#include "sz_file.h"

namespace rb2::modloader {
namespace {

std::string name_in(LittleReader& in) { return in.text(64).c_str(); }
Matrix matrix_in(LittleReader& in) {
    Matrix out;
    for (float& number : out) number = in.number();
    return out;
}

// A key that says the same as those on both sides says nothing.
void add_key(std::vector<OwnClips::Key>& keys, const OwnClips::Key& key) {
    if (keys.size() > 1 && keys.back().value == key.value && keys[keys.size() - 2].value == key.value) keys.back() = key;
    else keys.push_back(key);
}

std::array<float, 4> value_at(const std::vector<OwnClips::Key>& keys, float frame, bool turn) {
    const auto next = std::ranges::upper_bound(keys, frame, {}, &OwnClips::Key::frame);
    if (next == keys.begin()) return next->value;
    const auto last = next - 1;
    if (next == keys.end() || !(next->frame > last->frame)) return last->value;
    const float part = (frame - last->frame) / (next->frame - last->frame);
    float along = 0;
    for (size_t i = 0; i < 4; ++i) along += last->value[i] * next->value[i];
    std::array<float, 4> out;
    for (size_t i = 0; i < 4; ++i) out[i] = last->value[i] * (1 - part) + next->value[i] * (turn && along < 0 ? -part : part);  // a turn goes the shorter way
    return out;
}

}  // namespace

const OwnClips::Clip* OwnClips::find(std::string_view name) const {
    if (name.starts_with("anim_")) name.remove_prefix(5);
    if (name.ends_with(".mb")) name.remove_suffix(3);
    for (size_t at = name.find('_'); at != name.npos; at = name.find('_')) {
        name.remove_prefix(at + 1);
        if (const auto clip = std::ranges::find(clips, name, &Clip::name); clip != clips.end()) return &*clip;
    }
    return nullptr;
}

std::vector<std::optional<Matrix>> OwnClips::pose(const Clip& clip, float frame, float frames, size_t nodes) const {
    const float last = std::max(clip.frames - 1, 1.f);
    if (!std::isfinite(frame)) frame = 0;
    const float at = clip.mode == Clip::kOnce ? std::clamp(frame, 0.f, last) : clip.mode == Clip::kRound ? std::fmod(std::max(frame, 0.f), last) : last * std::clamp(frame / std::max(frames, 1.f), 0.f, 1.f);
    std::vector<Rest> now;
    for (const Bone& bone : bones) now.push_back(bone.rest);
    for (const Track& track : clip.tracks) {
        const auto value = value_at(track.keys, at, track.kind == Track::kTurn);
        Rest& bone = now[track.bone];
        if (track.kind == Track::kTurn) bone.turn = value;
        else std::copy_n(value.begin(), 3, (track.kind == Track::kPlace ? bone.place : bone.size).begin());
    }
    std::vector<Matrix> world;
    std::vector<std::optional<Matrix>> out(nodes);
    for (size_t i = 0; i < bones.size(); ++i) {
        Matrix own = turned_and_moved(now[i].turn, now[i].place);
        for (size_t n = 0; n < 9; ++n) own[n / 3 * 4 + n % 3] *= now[i].size[n / 3];
        world.push_back(bones[i].parent < i ? times(own, world[bones[i].parent]) : own);
        if (const uint32_t node = bones[i].node; node < nodes && !out[node]) out[node] = times(times(bones[i].before, world[i]), bones[i].after);
    }
    return out;
}

OwnClips read_xv2_clips(const Bytes& animations, const Bytes& model) {
    LittleReader from(model), in(animations);
    if (from.text(4) != "XV2H" || from.take<uint32_t>() != 1) throw std::runtime_error("the .xv2char that it goes with cannot be read");
    if (in.text(4) != "XV2A") throw std::runtime_error("it is not an .xv2anim");
    if (const uint32_t version = in.take<uint32_t>(); version != 1) throw std::runtime_error("it has version " + std::to_string(version) + ", not 1");
    OwnClips out;
    const uint32_t bones = from.count(4096, 200);
    from.bytes(28);
    if (in.take<uint32_t>() != bones) throw std::runtime_error("it does not fit the .xv2char that it goes with");
    const uint32_t clips = in.count(1 << 16, 140);
    const Matrix after = matrix_in(in);
    for (uint32_t i = 0; i < bones; ++i) {
        OwnClips::Bone& bone = out.bones.emplace_back();
        from.bytes(64);
        bone.parent = from.take<uint32_t>(), bone.node = from.take<uint32_t>();
        const auto back = inverse(matrix_in(from));
        const Matrix place = matrix_in(from);
        if (back && inverse(place)) bone.before = times(place, *back), bone.after = after;
        else bone.node = kNoBone;
        for (float& number : bone.rest.place) number = in.number();
        for (float& number : bone.rest.turn) number = in.number();
        for (float& number : bone.rest.size) number = in.number();
    }
    for (uint32_t i = 0; i < clips; ++i) {
        OwnClips::Clip& clip = out.clips.emplace_back();
        clip.name = name_in(in);
        name_in(in);  // what the other game calls it
        clip.mode = in.take<uint32_t>(), clip.frames = in.number();
        for (uint32_t left = in.count(1 << 16, 8); left; --left) {
            OwnClips::Track track{in.take<uint16_t>(), OwnClips::Track::kPlace, {}};
            const uint16_t kind = in.take<uint16_t>();
            for (uint32_t more = in.count(1 << 20, 20); more; --more) {
                OwnClips::Key key{in.number(), {}};
                for (float& number : key.value) number = in.number();
                if (!track.keys.empty() && key.frame < track.keys.back().frame) throw std::runtime_error("an animation of it goes back in time");
                add_key(track.keys, key);
            }
            track.kind = OwnClips::Track::Kind(kind);
            if (track.bone < bones && kind <= OwnClips::Track::kSize && !track.keys.empty()) clip.tracks.push_back(std::move(track));
        }
    }
    return out;
}

OwnClips read_sz_clips(const Bytes& model) {
    const SzFile sz = read_sz_file(model);
    OwnClips out;
    // Without that part the file does not say which bones of the game its own ones are.
    const auto after = sz.follow_back ? inverse(*sz.follow_back) : std::nullopt;
    if (!after) return out;
    for (size_t i = 0; i < sz.bones.size(); ++i) {
        const auto before = inverse(sz.follow[i].matrix);
        out.bones.push_back({sz.bones[i].parent, before ? sz.follow[i].node : kNoBone, {sz.bones[i].place, sz.bones[i].turn, {1, 1, 1}}, before.value_or(Matrix{}), *after});
    }
    for (const SzFile::Clip& from : sz.clips) {
        OwnClips::Clip& clip = out.clips.emplace_back(OwnClips::Clip{from.name, from.mode, float(from.frames), {}});
        size_t at = 0;
        for (const SzFile::Clip::Track& is : from.tracks) {
            OwnClips::Track turn{is.bone, OwnClips::Track::kTurn, {}}, place{is.bone, OwnClips::Track::kPlace, {}};
            for (uint32_t frame = 0; frame < from.frames; ++frame) {
                const uint8_t* const data = from.data.data() + size_t(frame) * from.stride + at;
                std::array<uint16_t, 4> halves;
                std::memcpy(halves.data(), data, 8);
                OwnClips::Key key{float(frame), {}};
                for (size_t n = 0; n < 4; ++n) key.value[n] = half_float(halves[n]);
                add_key(turn.keys, key);
                if (!is.moves) continue;
                std::memcpy(key.value.data(), data + 8, 12), key.value[3] = 0;
                add_key(place.keys, key);
            }
            at += is.moves ? 20 : 8;
            for (OwnClips::Track* track : {&turn, &place}) {
                for (const OwnClips::Key& key : track->keys)
                    for (const float number : key.value)
                        if (!std::isfinite(number)) throw std::runtime_error("it has a number that is none");
                if (!track->keys.empty()) clip.tracks.push_back(std::move(*track));
            }
        }
    }
    return out;
}

}  // namespace rb2::modloader
