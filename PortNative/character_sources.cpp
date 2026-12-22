#include "character_sources.h"

#include "paths.h"

namespace rb2::modloader {
namespace {

namespace fs = std::filesystem;
using Error = std::runtime_error;  // a wrong reference; reported with the path of character.json

// "characters/003", "characters/003_goku" or "characters/003/x" in the catalog "characters/" -> 3
uint32_t base_number(const ContentReference& reference, const std::string& catalog, const std::string& name) {
    if (reference.local) throw Error(name + ": reference does not point to the base-game catalog");
    if (!reference.path.starts_with(catalog)) throw Error(name + ": reference must use the " + catalog + " catalog");
    const std::string key = reference.path.substr(catalog.size());
    if (key.size() < 3 || (key.size() > 3 && key[3] != '/' && key[3] != '_')) throw Error(name + ": base-game catalog key must begin with a three-digit character ID");
    uint32_t number = 0;
    for (char c : key.substr(0, 3)) number = c >= '0' && c <= '9' ? number * 10 + (c - '0') : 1000;
    if (number > 99) throw Error(name + ": base-game character ID must be between 000 and 099");
    return number;
}

PartSource aura_base(const ContentReference& reference, const char* name, const char* wrong_type) {
    PartSource source;
    source.aura_type = !reference.path.starts_with("characters/");
    source.base = base_number(reference, source.aura_type ? "auras/" : "characters/", name);
    if (source.aura_type && *source.base > 25) throw Error(wrong_type);
    return source;
}

PartSources character_sources(const CharacterConfig& config, const fs::path& folder) {
    PartSources parts;
    auto local = [&](const ContentReference& reference, const char* missing, bool want_file = false) {
        const fs::path path = folder / from_utf8(reference.path);
        if (!(want_file ? is_own_file(path, folder) : is_own_folder(path, folder))) throw Error(missing + utf8(path));
        return path;
    };

    if (config.parameters) {
        if (config.parameters->local) parts.parameters.local = local(*config.parameters, "parameters: local record is missing or unsafe: ", true);
        else parts.parameters.base = base_number(*config.parameters, "characters/", "parameters");
    }
    if (config.moveset) {
        if (config.moveset->local) parts.moveset.local = local(*config.moveset, "moveset: local moveset directory is missing or unsafe: ");
        else parts.moveset.base = base_number(*config.moveset, "movesets/", "moveset");
    }
    if (config.attacks) {
        if (config.attacks->local) parts.attacks.local = local(*config.attacks, "attacks: local attack directory is missing or unsafe: ");
        else parts.attacks.base = base_number(*config.attacks, "attacks/", "attacks");
    }

    const char* wrong_aura = "aura: base-game aura type must be from 000 through 025";
    if (config.aura && config.aura->local) {
        const fs::path path = local(*config.aura, "aura: local aura directory is missing or unsafe: ");
        if (!config.aura_layout || config.aura_layout->local) throw Error("aura: local packages require an explicit base-game aura_layout");
        parts.aura = aura_base(*config.aura_layout, "aura", wrong_aura);
        parts.aura.local = path;
    } else if (config.aura_layout) {
        throw Error(config.aura ? "aura_layout is only valid with a local aura directory" : "aura_layout requires aura");
    } else if (config.aura) {
        parts.aura = aura_base(*config.aura, "aura", wrong_aura);
    }

    auto ui = [&](PartSource& part, const OptionalReference& reference, const char* name, const char* old_schema) {
        if (!reference) return;
        if (!reference->local) part.base = base_number(*reference, "ui/characters/", name);
        else if (old_schema && config.schema_version < 2) throw Error(old_schema);
        else part.local = folder / from_utf8(reference->path);  // looked at when it is used
    };
    ui(parts.character_select, config.ui.character_select, "ui.character_select", "ui.character_select: local progress/menu packages require schema version 2, 3 or 4");
    ui(parts.hud, config.ui.hud, "ui.hud", nullptr);
    ui(parts.name, config.ui.name, "ui.name", "ui.name: custom name textures require schema version 2, 3 or 4");

    const AudioReferences& audio = config.audio;
    if (audio.voice && audio.voice->local) {
        parts.voice.local = local(*audio.voice, "audio.voice: local voice directory is missing or unsafe: ");
        if (!audio.voice_layout) throw Error("audio.voice: local ADX files require an explicit base-game voice_layout");
        parts.voice.base = base_number(*audio.voice_layout, "voices/", "audio.voice_layout");
    } else if (audio.voice_layout) {
        throw Error(audio.voice ? "audio.voice_layout is only valid with a local voice directory" : "audio.voice_layout requires audio.voice");
    } else if (audio.voice) {
        parts.voice.base = base_number(*audio.voice, "voices/", "audio.voice");
    }
    if (audio.reaction) {
        if (audio.reaction->local) parts.reaction.local = local(*audio.reaction, "audio.reaction: local reaction directory is missing or unsafe: ");
        else parts.reaction.base = base_number(*audio.reaction, "reactions/", "audio.reaction");
    }

    if (!config.skills.empty()) throw Error("skills: declarative skill references are reserved but are not supported by schema version 1");
    if (config.ultimate) throw Error("ultimate: declarative Ultimate Attack references are reserved but are not supported by schema version 1");
    return parts;
}

PartSources form_sources(const Form& form, const CharacterConfig& config, const fs::path& folder) {
    PartSources parts;
    auto local = [&](const ContentReference& reference, const char* missing, bool want_file = false) {
        const fs::path path = folder / from_utf8(reference.path);
        if (!(want_file ? is_own_file(path, folder) : is_own_folder(path, folder))) throw SourceError("invalid_character_form", missing, path);
        return path;
    };

    if (!form.model) throw Error("schema 2/3/4 forms require a model source");
    if (form.model->local) parts.model.local = folder / from_utf8(form.model->path);  // looked at by find_archives
    else parts.model.base = base_number(*form.model, "characters/", "form.model");
    if (form.parameters) {
        if (form.parameters->local) parts.parameters.local = local(*form.parameters, "form.parameters local record is missing or unsafe", true);
        else parts.parameters.base = base_number(*form.parameters, "characters/", "form.parameters");
    }
    if (form.moveset) {
        if (form.moveset->local) parts.moveset.local = local(*form.moveset, "form.moveset local directory is missing or unsafe");
        else parts.moveset.base = base_number(*form.moveset, "movesets/", "form.moveset");
    }
    if (form.attacks) {
        if (form.attacks->local) parts.attacks.local = local(*form.attacks, "form.attacks local directory is missing or unsafe");
        else parts.attacks.base = base_number(*form.attacks, "attacks/", "form.attacks");
    }

    const char* wrong_aura = "form aura type must be from 000 through 025";
    if (form.aura && form.aura->local) {
        const fs::path path = local(*form.aura, "form.aura local directory is missing or unsafe");
        const OptionalReference& layout = form.aura_layout ? form.aura_layout : config.aura_layout;
        if (!layout || layout->local) throw Error("local form aura requires a base-game aura_layout");
        parts.aura = aura_base(*layout, "form.aura", wrong_aura);
        parts.aura.local = path;
    } else if (form.aura_layout) {
        throw Error(form.aura ? "form.aura_layout is only valid with a local aura directory" : "form.aura_layout requires form.aura");
    } else if (form.aura) {
        parts.aura = aura_base(*form.aura, "form.aura", wrong_aura);
    }

    auto ui = [&](PartSource& part, const OptionalReference& reference, const char* name) {
        if (!reference) return;
        if (!reference->local) part.base = base_number(*reference, "ui/characters/", name);
        else if (!form.presentation_id) throw Error("local form UI requires presentation_id");
        else part.local = folder / from_utf8(reference->path);  // looked at when it is used
    };
    ui(parts.character_select, form.ui.character_select, "form.ui.character_select");
    ui(parts.hud, form.ui.hud, "form.ui.hud");
    ui(parts.name, form.ui.name, "form.ui.name");

    const AudioReferences& audio = form.audio;
    if (audio.voice && audio.voice->local) {
        parts.voice.local = local(*audio.voice, "form.audio.voice local directory is missing or unsafe");
        const OptionalReference& layout = audio.voice_layout ? audio.voice_layout : config.audio.voice_layout;
        if (!layout) throw Error("local form voice requires a base-game voice_layout");
        if (layout->local) throw Error("form.audio.voice_layout must reference the base-game catalog");
        parts.voice.base = base_number(*layout, "voices/", "form.audio.voice_layout");
    } else if (audio.voice_layout) {
        throw Error("form.audio.voice_layout is only valid with a local voice directory");
    } else if (audio.voice) {
        parts.voice.base = base_number(*audio.voice, "voices/", "form.audio.voice");
    }
    if (audio.reaction) {
        if (audio.reaction->local) parts.reaction.local = local(*audio.reaction, "form.audio.reaction local directory is missing or unsafe");
        else parts.reaction.base = base_number(*audio.reaction, "reactions/", "form.audio.reaction");
    }
    return parts;
}

}  // namespace

CharacterSources find_sources(const CharacterConfig& config, const fs::path& folder) {
    CharacterSources sources;
    const char* status = "invalid_character_composition";
    try {
        if (config.extends) sources.extends = base_number(*config.extends, "characters/", "extends");
        sources.character = character_sources(config, folder);
        status = "invalid_character_form";
        for (const Form& form : config.forms) sources.forms.push_back(form_sources(form, config, folder));
    } catch (const SourceError&) {
        throw;
    } catch (const Error& error) {
        throw SourceError(status, error.what(), folder / "character.json");
    }
    return sources;
}

}  // namespace rb2::modloader
