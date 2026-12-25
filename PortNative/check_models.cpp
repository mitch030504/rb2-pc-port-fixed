// check_models MODLOADER [CHARACTER_COSTUME...] : prints what lies beside models from other games, and which face these get, such as 304_D_2p.
// check_models convert FILE SPR IORAM VRAM : writes the converted model over the last three.
// check_models clip FILE NAME FRAME FRAMES : where the animation of a file puts the game's first eight bones.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>

#include "model_files.h"
#include "other_model.h"

using namespace rb2::modloader;

static Bytes read_all(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

static int convert(char** files) try {
    Bytes data[4];
    for (int i = 0; i < 4; ++i) data[i] = read_all(files[i]);
    for (const std::string& lost : convert_model(std::filesystem::path(files[0]).extension().string(), data[0], data[1], data[2], data[3])) std::puts(lost.c_str());
    for (int i = 1; i < 4; ++i) std::ofstream(files[i], std::ios::binary).write(reinterpret_cast<const char*>(data[i].data()), std::streamsize(data[i].size()));
    return 0;
} catch (const std::runtime_error& error) {
    std::puts(error.what());
    return 1;
}

static int clip(char** words) try {
    const OwnClips clips = read_own_clips({.file = words[0]});
    const OwnClips::Clip* const clip = clips.find(words[1]);
    std::printf("%s\n", clip ? clip->name.c_str() : "none");
    if (!clip) return 0;
    for (const auto& place : clips.pose(*clip, float(std::atof(words[2])), float(std::atof(words[3])), 8)) {
        for (size_t i = 0; place && i < 16; ++i) std::printf("%g ", std::round((*place)[i] * 1000) / 1000 + 0.);
        std::puts(place ? "" : "-");
    }
    return 0;
} catch (const std::runtime_error& error) {
    std::puts(error.what());
    return 1;
}

// A chain on a made-up model: five bones in a row, two tenths apart and one above the ground, called A1, A2... and TAIL1, TAIL2...
// The model goes sideways for 60 steps, 5 centimetres each, and then stands. Prints where the last bone is in the model.
static void swing(const SwingChain& chain) {
    std::vector<SwingBone> bones{{"ROOT"}};
    std::vector<Placed> local(1);
    for (const std::string name : {"A", "TAIL"})
        for (int i = 1; i <= 5; ++i) {
            local.push_back({.place = i == 1 ? Vec3{0, 1, 0} : Vec3{0, 0, .2f}});
            bones.push_back({name + std::to_string(i), i == 1 ? 0 : int(bones.size()) - 1, local.back()});
        }
    Swings swing({.chains = {&chain}}, bones);
    std::printf("swing %s:", chain.root.c_str());
    if (!swing.count()) return void(std::puts(" no bones"));
    float stretched = 0;
    for (int step = 0; step <= 1000; ++step) {
        const Placed model{.place = {float(std::min(step, 60)) * .05f, 0, 0}};
        std::vector<Placed> moved = local;
        swing.move(moved, &model, step > 500 ? 0x37 : -1);  // stands and charges
        moved = place_bones(moved, bones);
        const auto last = [&](const std::vector<Placed>& all) { return all[chain.root.starts_with("TAIL") ? 10 : 5].place; };
        for (size_t i = 1; i < bones.size(); ++i) {
            const Vec3 &a = moved[i].place, &b = moved[size_t(bones[i].parent)].place;
            stretched = std::max(stretched, std::abs(std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) - std::hypot(local[i].place[0], local[i].place[1], local[i].place[2])));
            if (!std::isfinite(a[0] + a[1] + a[2])) stretched = INFINITY;
        }
        if (step == 60 || step == 1000) std::printf(" %.2f %.2f %.2f", last(moved)[0] + 0., last(moved)[1] + 0., last(moved)[2] + 0.);
    }
    std::puts(stretched < 1e-3f ? "" : " STRETCHED");
}

// All chains of a file on a made-up model that stands: two thighs, four strands of a skirt round them and a tail behind. It lifts its left leg to the
// front and then to the back, goes a step to the side with its body and then stands on the ground again. Prints how near the skirt came to that leg each
// time, how far neighbours in the skirt came apart, where the end of the tail is, and how far the skirt is from its pose before and after the end.
static void dance(const SwingFile& file) {
    std::vector<SwingBone> bones{{"HIPS", -1, {.place = {0, 1, 0}}}};
    const auto add = [&](const std::string& name, int parent, Vec3 place) { return bones.push_back({name, parent, {.place = place}}), int(bones.size()) - 1; };
    const int thigh = add("THIGH_L", 0, {.1f, 0, 0}), knee = add("CALF_L", thigh, {0, -.4f, 0});
    add("CALF_R", add("THIGH_R", 0, {-.1f, 0, 0}), {0, -.4f, 0});
    std::vector<std::vector<int>> strands;
    for (const auto& [name, x, z] : {std::tuple("FR", 0.f, .2f), {"LT", .3f, 0.f}, {"BK", 0.f, -.2f}, {"RT", -.3f, 0.f}}) {
        std::vector<int>& strand = strands.emplace_back();
        for (int i = 1; i <= 4; ++i) strand.push_back(add("SKT_" + std::string(name) + "_01_" + std::to_string(i), i == 1 ? 0 : strand.back(), i == 1 ? Vec3{x, 0, z} : Vec3{0, -.1f, 0}));
    }
    int tail = 0;
    for (int i = 1; i <= 3; ++i) tail = add("TAIL" + std::to_string(i), tail, {0, 0, -.2f});
    SwingParts all{.chains = {}, .rigs = file.rigs};
    for (const SwingChain& chain : file.chains) all.chains.push_back(&chain);
    Swings swings(all, bones);
    std::vector<Placed> local, moved;
    for (const SwingBone& bone : bones) local.push_back(bone.rest);
    const Placed model;
    const auto far = [](const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); };
    float nearest = 9, apart = 0;
    const auto step = [&](int action) {
        moved = local, swings.move(moved, &model, action), moved = place_bones(moved, bones);
        const Vec3 &a = moved[size_t(thigh)].place, &b = moved[size_t(knee)].place;
        for (size_t s = 0; s < strands.size(); ++s)
            for (size_t i = 1; i < strands[s].size(); ++i) {
                const Vec3 &at = moved[size_t(strands[s][i])].place, &next = moved[size_t(strands[(s + 1) % strands.size()][i])].place;
                apart = std::max(apart, far(at, next));
                for (int part = 0; part <= 20; ++part) nearest = std::min(nearest, far(at, {std::lerp(a[0], b[0], part / 20.f), std::lerp(a[1], b[1], part / 20.f), std::lerp(a[2], b[2], part / 20.f)}));
            }
    };
    const auto lift = [&](int from, int to) {
        nearest = 9;
        for (int i = from; i != to; i += to > from ? 1 : -1) {
            const float angle = float(i) * 3.14159265f / 180, c = std::cos(angle), s = std::sin(angle);
            local[size_t(thigh)].axes = {{{1, 0, 0}, {0, c, -s}, {0, s, c}}};
            step(5);
        }
        return nearest;
    };
    const float front = lift(0, 90), back = (lift(90, 0), lift(0, -90));
    for (int i = 0; i < 10; ++i) local[0].place[0] += .02f, step(5);
    const Vec3 end = moved[size_t(tail)].place;
    const auto far_off = [&] {
        float off = 0;
        const std::vector<Placed> pose = place_bones(local, bones);
        for (const auto& strand : strands)
            for (const int bone : strand) off = std::max(off, far(moved[size_t(bone)].place, pose[size_t(bone)].place));
        return off;
    };
    const float before = far_off();
    for (int i = 0; i < 12; ++i) step(0);
    std::printf("dance: leg %.3f %.3f apart %.3f tail %.3f %.3f %.3f off %.3f %.3f\n", front, back, apart, end[0] + 0., end[1] + 0., end[2] + 0., before, far_off());
}

// Shapes on a made-up model of three bones that stands somewhere, turned: the second (the jaw) turns and sinks, the third (a lid) turns.
static void show(const FaceShapes& face) {
    std::printf("%zu moves\n", face.vertices.empty() ? 0 : face.vertices[0].moves.size());
    const auto turned = [](float degrees, Vec3 place) {
        const float c = std::cos(degrees * 3.14159265f / 180), s = std::sin(degrees * 3.14159265f / 180);
        return Placed{{{{1, 0, 0}, {0, c, s}, {0, -s, c}}}, place};
    };
    struct { uint32_t eye, mouth; float jaw, lid; } const cases[] = {{0, 0, 0, 0}, {1, 1, 0, 0}, {9, 9, 0, 0}, {0, 0, 10, 0}, {0, 0, 40, 0}, {0, 0, 0, 10}, {0, 0, 0, 90}};
    for (const auto& is : cases) {
        const Placed bones[] = {turned(90, {5, 1, 2}), {turned(90 + is.jaw, {}).axes, {5, 1, 3 - is.jaw / 100}}, turned(is.lid, {})};
        std::printf("shapes %u %u %g %g:", is.eye, is.mouth, is.jaw, is.lid);
        std::vector<float> kept, now = face.show(bones, is.eye, is.mouth, kept, {});
        for (const float part : now) std::printf(" %g", std::round(part * 1000) / 1000);
        for (int i = 0; i < 100; ++i) now = face.show(bones, is.eye, is.mouth, kept, {});
        std::printf(" then");
        for (const float part : now) std::printf(" %g", std::isfinite(part) ? std::round(part * 1000) / 1000 : 999);
        std::puts("");
    }
    for (const auto& picture : face.eye_pictures)
        for (const auto& look : face.looks) {
            const auto to = FaceShapes::look_at(picture, look, {.75f, .5f});
            std::printf("look %g %g\n", to[0], to[1]);
        }
    if (face.looks.empty()) return;
    // The eyes: an opponent in front, 20 degrees to the side and up, far to the side, behind, none. Then a bone of the eye that turns.
    const auto see = [&](const char* what, std::span<const Placed> bones, FaceShapes::Play& play, const std::optional<Vec3>& at) {
        std::array<float, 6> first = face.look(bones, 0, 0, play, at), last{};
        for (int i = 0; i < 100; ++i) last = face.look(bones, 0, 0, play, at);
        std::printf("%s:", what);
        for (const auto* const look : {&first, &last})
            for (const float number : *look) std::printf(" %g", std::isfinite(number) ? std::round(number * 1000) / 1000 + 0. : 999);
        std::puts("");
    };
    const Placed still[] = {turned(0, {5, 1, 2}), turned(0, {5, 1, 3}), turned(0, {})}, rolled[] = {still[0], turned(90, {5, 1, 3}), still[2]};
    const float aside = std::tan(20 * 3.14159265f / 180) * 10;
    if (face.follow) {
        for (const auto& [name, at] : std::initializer_list<std::pair<const char*, std::optional<Vec3>>>{
                 {"eyes front", Vec3{5, 1, 12}}, {"eyes aside", Vec3{5 + aside, 1, 12}}, {"eyes up", Vec3{5, 1 + aside, 12}}, {"eyes far", Vec3{25, 1, 3}}, {"eyes behind", Vec3{6, 1, -8}}, {"eyes alone", {}}}) {
            FaceShapes::Play play;
            see(name, still, play, at);
        }
        FaceShapes::Play play;
        see("eyes roll", rolled, play, {});
    }
    for (int track = 0; track < int(face.tracks.size()); ++track)
        for (const uint32_t frame : {0u, 1u, 9u}) {
            FaceShapes::Play play{.track = track, .frame = frame};
            std::vector<float> kept;
            std::printf("track %u at %u:", face.tracks[size_t(track)].id, frame);
            for (const float part : face.show(still, 0, 0, kept, play)) std::printf(" %g", std::isfinite(part) ? std::round(part * 1000) / 1000 : 999);
            for (const float number : face.look(still, 0, 0, play, {})) std::printf(" %g", std::isfinite(number) ? std::round(number * 1000) / 1000 + 0. : 999);
            std::puts("");
        }
}

int main(int argc, char** argv) {
    if (argc == 6 && std::string_view(argv[1]) == "convert") return convert(argv + 2);
    if (argc == 6 && std::string_view(argv[1]) == "clip") return clip(argv + 2);
    try {
        std::printf("shaders: %zu bytes\n", read_first_game_shaders(argv[1]).size());
    } catch (const std::exception& error) {
        std::puts(error.what());
    }
    std::vector<Diagnostic> diagnostics;
    const ModelFiles files = find_model_files(argv[1], diagnostics);
    // The three files of a character of the game, here in the folder "game" and called 0, 1 and 2.
    ModFolders mods = scan_mod_folders(argv[1]);
    use_other_models(files, mods, "012_x_0_1p_PS3_i.zpak\n012_x_0_1p_PS3_s.zpak\n012_x_0_1p_PS3_v.zpak\n", [&](uint32_t number) { return read_all(std::filesystem::path(argv[1]) / "game" / std::to_string(number)); },
                     std::filesystem::path(argv[1]) / "Cache" / "Xv2Models", diagnostics);
    for (const auto& [name, file] : mods.replacements) std::printf("game's %s: %s\n", name.c_str(), file.path.filename().string().c_str());
    for (const AcceptedMod& mod : mods.mods)
        for (const LocalArchive& archive : mod.archives.archives) std::printf("mod's %u%s: %s\n", archive.name.number, archive.name.damaged ? " torn" : "", archive.path.filename().string().c_str());
    for (const ModelName& name : files.without_glow) std::printf("no glow: %u_%up\n", name.character, name.costume);
    for (const auto* list : {&files.swinging, &files.tails})
        for (const ModelSwings& file : *list) {
            std::printf("%s of %u\n", file.file.filename().string().c_str(), file.character);
            if (file.character >= 600) dance(file.swings);
            else for (const SwingChain& chain : file.swings.chains) swing(chain);
        }
    for (const uint32_t form : {234u, 304u, 305u})
        for (const SwingChain* chain : files.swings({}, form).chains) std::printf("%u has %s\n", form, chain->root.c_str());
    for (const ModelFace& face : files.faces) {
        std::printf("face %s\n", face.file.filename().string().c_str());
        for (const FaceRegion& region : face.poses.regions)
            for (const float picture : {-1.f, 0.f, 1.f, 2.5f, 9.f}) {
                const auto poses = face.poses.look(region, picture);
                for (size_t i = 0; i < poses.size(); ++i) {
                    std::printf("%s %g %s:", region.mouth ? "mouth" : "eye", picture, face.poses.bones[region.bones[i].bone].c_str());
                    for (const float number : matrix(poses[i])) std::printf(" %g", std::round(number * 1000) / 1000 + 0.);
                    std::puts("");
                }
            }
    }
    for (const ModelShapes& file : files.shapes) {
        std::printf("shapes of %s\n", file.file.filename().string().c_str());
        show(file.shapes);
    }
    for (int i = 2; i < argc; ++i) {
        const std::string_view name = argv[i];
        const ModelFace* face = files.face({}, uint32_t(std::atoi(argv[i])), uint32_t(std::atoi(argv[i] + name.rfind('_') + 1)), name.contains("_D_"));
        std::printf("%s: %s\n", argv[i], face ? face->file.filename().string().c_str() : "none");
        if (const ModelShapes* const own = files.shapes_of({}, uint32_t(std::atoi(argv[i])), uint32_t(std::atoi(argv[i] + name.rfind('_') + 1)), name.contains("_D_")))
            std::printf("%s has %s\n", argv[i], own->file.filename().string().c_str());
    }
    for (const auto& d : diagnostics) std::printf("%s %s: %s\n", d.status.c_str(), d.mod.c_str(), d.message.c_str());
}
