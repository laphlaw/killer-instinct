/* SDL counterpart of the Mac validated pack loader. Same packaged JSON plans,
 * SHA256 media identity, bounded routes, presets and independent pack choices. */
#include "settings.h"
#include "platform/desktop/game/audio.h"
#include "platform/desktop/game/combo_presentation.h"
#include "third_party/nlohmann/json.hpp"
#include "third_party/picosha2/picosha2.h"
#include <filesystem>
#include <fstream>
#include <regex>
#include <cmath>
using json = nlohmann::json;
namespace fs = std::filesystem;
static json presets, music, voices, graphics, choices;
static std::string preset;

static std::vector<uint8_t> read(const fs::path &p, size_t limit) {
    auto n = fs::file_size(p);
    if (n > limit) {
        throw std::runtime_error("Oversized file: " + p.string());
    }
    std::ifstream in(p, std::ios::binary);
    std::vector<uint8_t> data(n);
    if (!in.read((char *)data.data(), n)) {
        throw std::runtime_error("Cannot read " + p.string());
    }
    return data;
}

static json document(const fs::path &p) {
    auto data = read(p, 4 * 1024 * 1024);
    return json::parse(data.begin(), data.end());
}

static void require(bool ok, const char *why) {
    if (!ok) {
        throw std::runtime_error(why);
    }
}

static json media(json route, const fs::path &root, const std::string &pack, bool audio,
                  bool voice) {
    require(route.is_object() && route.at("pack") == pack, "Wrong media pack");
    std::string rel = route.at("file");
    fs::path relative(rel);
    require(!rel.empty() && !relative.is_absolute() && rel.find('\\') == std::string::npos,
            "Invalid media path");
    for (const auto &part : relative) {
        require(part != "..", "Parent traversal in media path");
    }
    auto path = fs::canonical(root / relative);
    auto local = path.lexically_relative(root);
    require(!local.empty() && *local.begin() != "..", "Media escapes presentation root");
    auto data = read(path, audio ? 64 * 1024 * 1024 : 8 + 150 * 32 * 3);
    require(picosha2::hash256_hex_string(data) == route.at("sha256"), "Changed media SHA256");
    if (audio) {
        require(route.at("provider") == "replacement" && route.at("channels") == 1 &&
                    route.at("sample_rate") == 31250,
                "Invalid audio format/route");
        require(route.at("gain_db").is_number(), "Non-numeric audio gain");
        double gain = route.at("gain_db");
        require(std::isfinite(gain) && gain >= -60 && gain <= 12, "Invalid audio gain");
        if (route.contains("loop") && !route["loop"].is_null()) {
            auto loop = route["loop"];
            require(!voice && loop.is_object() && loop.at("start_frame").is_number_unsigned() &&
                        loop.at("end_frame").is_number_unsigned() &&
                        route.at("frames").is_number_unsigned(),
                    "Invalid audio loop");
            require(loop["start_frame"].get<uint64_t>() < loop["end_frame"].get<uint64_t>() &&
                        loop["end_frame"].get<uint64_t>() <= route["frames"].get<uint64_t>(),
                    "Loop exceeds audio frames");
        }
    } else {
        require(data.size() >= 8 && std::equal(data.begin(), data.begin() + 4, "KICL"),
                "Invalid combo graphics header");
        unsigned w = data[4] * 256 + data[5], h = data[6] * 256 + data[7];
        require(w && w <= 150 && h && h <= 32 && data.size() == 8 + w * h * 3 &&
                    route["width"] == w && route["height"] == h,
                "Invalid combo graphics dimensions");
        for (size_t i = 8; i < data.size(); i += 3) {
            require(!(data[i] & 128) && data[i + 2] <= 4, "Invalid combo graphics pixel");
        }
    }
    route["path"] = path.string();
    return route;
}

static json audioRoutes(const json &plan, const fs::path &root, const std::string &category,
                        const std::string &pack) {
    require(plan.at(category + "_pack").at("id") == pack && plan.at(category).is_object(),
            "Invalid audio plan pack");
    json out = json::object();
    for (auto it = plan[category].begin(); it != plan[category].end(); ++it) {
        const auto &cue = it.key();
        auto route = it.value();
        require(route.is_object(), "Invalid audio cue");
        if (route.at("provider") == "original") {
            continue;
        }
        bool voice = category == "voices", supported = false;
        if (voice) {
            for (unsigned i = 0; i < KI_COMBO_NONE; ++i) {
                if (cue == ki_combo_cue((KiComboRating)i)) {
                    supported = true;
                }
            }
        } else {
            supported =
                cue == "music.selection" || cue == "music.credits" || cue == "music.humiliation" ||
                std::regex_match(cue,
                                 std::regex("music\\.stage\\.[a-z0-9]+(-[a-z0-9]+)*\\.slot[0-3]"));
        }
        require(supported, "Unsupported replacement cue");
        if (route.contains("variants")) {
            require(voice && route["variants"].is_array() && !route["variants"].empty() &&
                        route["variants"].size() <= 32,
                    "Invalid voice variants");
            json variants = json::array();
            for (const auto &v : route["variants"]) {
                variants.push_back(media(v, root, pack, true, true));
            }
            out[cue] = {{"variants", variants}};
        } else {
            out[cue] = media(route, root, pack, true, voice);
        }
    }
    return out;
}

static bool selectPreset(std::string id) {
    if (id == "enhanced" || id == "remix") {
        id = "remastered";
    }
    if (!presets.contains(id)) {
        return false;
    }
    preset = id;
    choices = presets[id];
    return true;
}

/* The preset is a shortcut: it names the preset every row matches, or custom. */
static void setChoice(const std::string &key, const std::string &value) {
    choices[key] = value;
    preset = "custom";
    for (std::string id : {"original", "remastered"}) {
        if (presets[id] == choices) {
            preset = id;
        }
    }
}

extern "C" bool ki_sdl_settings_init(const char *resources, const char *requested,
                                     const char *viewport, const char *stages,
                                     const char *gameplay) {
    try {
        auto root = fs::canonical(fs::path(resources) / "presentation");
        presets = json::object();
        music = json::object();
        voices = json::object();
        graphics = json::object();
        const json original = {{"music", "original"},  {"sfx", "original"},
                               {"voices", "original"}, {"graphics", "original"},
                               {"fmvs", "original"},   {"viewport", "original-4:3"},
                               {"stages", "ki1"},      {"gameplay", "original"}};
        for (std::string id : {"original", "remastered"}) {
            auto config = document(root / "presets" / (id + ".json"));
            require(config.is_object() && config.size() == 3 &&
                        config.at("schema_version").is_number_integer() &&
                        config["schema_version"] == 1 && config.at("id") == id &&
                        config.at("selections").is_object() && config["selections"].size() == 8,
                    "Invalid preset schema");
            auto s = config["selections"];
            for (auto it = original.begin(); it != original.end(); ++it) {
                require(s.contains(it.key()) && s[it.key()].is_string(),
                        "Missing preset selection");
                if (id != "original" &&
                    (it.key() == "music" || it.key() == "voices" || it.key() == "graphics")) {
                    continue;
                }
                if (id != "original" && it.key() == "viewport" && s[it.key()] == "flat-16:9-poc") {
                    continue;
                }
                if (id != "original" && it.key() == "stages" &&
                    (s[it.key()] == "ki2" || s[it.key()] == "random")) {
                    continue;
                }
                if (id != "original" && it.key() == "gameplay" && s[it.key()] == "enhanced") {
                    continue;
                }
                require(s[it.key()] == it.value(), "Unsupported presentation replacement");
            }
            auto plan = document(root / "plans" / (id + ".json"));
            require(plan.at("schema_version") == 1 && plan.at("preset") == id &&
                        plan.at("selections") == s,
                    "Plan does not match preset");
            for (std::string category : {"music", "voices"}) {
                std::string pack = s[category];
                if (pack != "original") {
                    (category == "music" ? music : voices)[pack] =
                        audioRoutes(plan, root, category, pack);
                }
            }
            std::string pack = s["graphics"];
            if (pack != "original") {
                require(plan.at("graphics_pack").at("id") == pack &&
                            plan.at("graphics").is_object() && plan["graphics"].size() == 2 &&
                            plan["graphics"].contains("combo.crazy") &&
                            plan["graphics"].contains("combo.godlike"),
                        "Invalid graphics plan");
                graphics[pack] = json::object();
                for (auto it = plan["graphics"].begin(); it != plan["graphics"].end(); ++it) {
                    graphics[pack][it.key()] = media(it.value(), root, pack, false, false);
                }
            }
            presets[id] = s;
        }
        require(selectPreset(requested ? requested : "original"), "Unknown presentation preset");
        if (viewport) {
            std::string v = viewport;
            if (v == "glacius-16:9-poc") {
                v = "flat-16:9-poc";
            }
            require(v == "original-4:3" || v == "flat-16:9-poc", "Unsupported viewport");
            setChoice("viewport", v);
        }
        if (stages) {
            std::string v = stages;
            require(v == "ki1" || v == "ki2" || v == "random", "Unsupported stages");
            setChoice("stages", v);
        }
        if (gameplay) {
            std::string v = gameplay;
            require(v == "original" || v == "enhanced", "Unsupported gameplay");
            setChoice("gameplay", v);
        }
        return true;
    } catch (const std::exception &e) {
        fprintf(stderr, "Presentation configuration error: %s\n", e.what());
        return false;
    }
}

extern "C" const char *ki_sdl_preset() {
    return preset.c_str();
}

extern "C" const char *ki_sdl_choice(const char *key) {
    return choices.at(key).get_ref<const std::string &>().c_str();
}

extern "C" bool ki_sdl_settings_apply(bool audio) {
    return !audio || (ki_audio_select_music_pack(ki_sdl_choice("music")) &&
                      ki_audio_select_voice_pack(ki_sdl_choice("voices")));
}

extern "C" bool ki_sdl_settings_load(KiComboLabels *labels, bool audio) {
    try {
        if (audio) {
            for (auto pack = music.begin(); pack != music.end(); ++pack) {
                for (auto cue = pack.value().begin(); cue != pack.value().end(); ++cue) {
                    auto t = cue.value();
                    std::string path = t["path"];
                    unsigned first = 0, last = 0;
                    if (t.contains("loop") && !t["loop"].is_null()) {
                        first = t["loop"]["start_frame"];
                        last = t["loop"]["end_frame"];
                    }
                    double gain = t["gain_db"];
                    bool ok;
                    if (cue.key() == "music.credits") {
                        ok = ki_audio_load_pack_credits_music(pack.key().c_str(), path.c_str(),
                                                              first, last, gain);
                    } else if (cue.key() == "music.humiliation") {
                        ok = ki_audio_load_pack_humiliation_music(pack.key().c_str(), path.c_str(),
                                                                  first, last, gain);
                    } else if (cue.key() == "music.selection") {
                        ok = ki_audio_load_pack_music(pack.key().c_str(), nullptr, 0, path.c_str(),
                                                      first, last, gain);
                    } else {
                        auto name = cue.key();
                        size_t pos = name.find(".slot");
                        std::string stage = name.substr(12, pos - 12);
                        ok = ki_audio_load_pack_music(pack.key().c_str(), stage.c_str(),
                                                      name.back() - '0', path.c_str(), first, last,
                                                      gain);
                    }
                    require(ok, "Cannot load music PCM");
                }
            }
        }
        if (audio) {
            for (auto pack = voices.begin(); pack != voices.end(); ++pack) {
                for (auto cue = pack.value().begin(); cue != pack.value().end(); ++cue) {
                    auto group = cue.value().contains("variants") ? cue.value()["variants"]
                                                                  : json::array({cue.value()});
                    for (const auto &t : group) {
                        std::string path = t["path"];
                        require(ki_audio_load_pack_voice(pack.key().c_str(), cue.key().c_str(),
                                                         path.c_str(), t["gain_db"]),
                                "Cannot load voice PCM");
                    }
                }
            }
        }
        for (const auto &pack : graphics) {
            std::string a = pack["combo.crazy"]["path"], b = pack["combo.godlike"]["path"];
            require(ki_combo_labels_load(labels, a.c_str(), b.c_str()), "Cannot load combo labels");
        }
        require(ki_sdl_settings_apply(audio), "Cannot activate selected audio packs");
        return true;
    } catch (const std::exception &e) {
        fprintf(stderr, "Presentation media error: %s\n", e.what());
        return false;
    }
}

extern "C" void ki_sdl_settings_log() {
    ki_audio_enhanced_attract(ki_sdl_choice("gameplay") == std::string("enhanced"));
    fprintf(stderr,
            "MAC_PRESENTATION preset=%s music=%s sfx=%s voices=%s graphics=%s fmvs=%s viewport=%s "
            "stages=%s gameplay=%s replacement_playback=%d\n",
            preset.c_str(), ki_sdl_choice("music"), ki_sdl_choice("sfx"), ki_sdl_choice("voices"),
            ki_sdl_choice("graphics"), ki_sdl_choice("fmvs"), ki_sdl_choice("viewport"),
            ki_sdl_choice("stages"), ki_sdl_choice("gameplay"),
            music.contains(ki_sdl_choice("music")));
}

extern "C" void ki_sdl_settings_cycle(unsigned row, int direction) {
    if (row == 0) {
        selectPreset(preset == "remastered" ? "original" : "remastered");
        return;
    }
    static const char *keys[] = {"preset",   "music",  "voices",  "graphics",
                                 "viewport", "stages", "gameplay"};
    if (row > 6) {
        return;
    }
    std::string key = keys[row];
    std::vector<std::string> ids;
    if (row == 4) {
        ids = {"original-4:3", "flat-16:9-poc"};
    } else if (row == 5) {
        ids = {"ki1", "ki2", "random"};
    } else if (row == 6) {
        ids = {"original", "enhanced"};
    } else {
        ids = {"original"};
        const json &packs = row == 1 ? music : row == 2 ? voices : graphics;
        for (auto it = packs.begin(); it != packs.end(); ++it) {
            ids.push_back(it.key());
        }
    }
    auto found = std::find(ids.begin(), ids.end(), choices[key].get<std::string>());
    size_t at = found == ids.end() ? 0 : found - ids.begin();
    setChoice(key, ids[(at + ids.size() + direction) % ids.size()]);
}
