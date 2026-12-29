#include "client/ui/Scene.hpp"

#include "client/systems/text/FormatCodes.hpp"
#include "client/ui/draw/Color.hpp"

#include <utility>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>

namespace perlin::ui {
    SceneNode& SceneBuilder::Add(SceneNode&& node) {
        return Current().emplace_back(std::move(node));
    }

    SceneNode& SceneBuilder::Add(const SceneNode& node) {
        return Current().emplace_back(node);
    }

    SceneNode& SceneBuilder::Begin() {
        SceneNode& added = Add();
        stack.push_back(&added.children);
        return added;
    }

    SceneNode& SceneBuilder::Begin(SceneNode&& node) {
        SceneNode& added = Add(std::move(node));
        stack.push_back(&added.children);
        return added;
    }

    void SceneBuilder::End() {
        if (stack.size() <= 1)
            return;
        stack.pop_back();
    }

    std::string SceneNumber(float v) {
        char buffer[32];
        if (std::fabs(v - std::round(v)) < 0.0005f)
            std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(std::lround(v)));
        else
            std::snprintf(buffer, sizeof(buffer), "%.3f", v);
        return buffer;
    }

    std::vector<SceneRun> ParseFormatRuns(const std::string& text, const std::string& baseColor, float alpha,
                                          bool breaks) {
        std::vector<SceneRun> out;
        if (text.empty())
            return out;
        const auto append = [&]() -> SceneRun& {
            auto& run = out.emplace_back();
            run.color = baseColor;
            if (!baseColor.empty())
                run.colored = "1";
            return run;
        };
        if (!text.contains("\xc2\xa7") && !text.contains('\n') && !text.contains('\r')) {
            append().text = text;
            return out;
        }
        auto runs = ParseFormatCodes(text, breaks);
        out.reserve(runs.size());
        const int alphaByte = std::clamp(static_cast<int>(std::lround(alpha * 255.0f)), 0, 255);
        for (auto& run : runs) {
            auto& r = append();
            if (run.lineBreak) {
                r.text = "\n";
                continue;
            }
            r.text = std::move(run.text);
            if (run.hasColor) {
                r.colored = "1";
                r.color = draw::HexRgba((run.rgb << 8) | static_cast<uint32_t>(alphaByte));
            }
            if (run.bold)
                r.weight = "bold";
            if (run.italic)
                r.style = "italic";
            r.strike = run.strike;
            r.underline = run.underline;
        }
        return out;
    }

    std::vector<SceneRun> ParseFormatLines(const std::string& text, const std::string& baseColor) {
        std::vector<SceneRun> out;
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find('\n', start);
            if (end == std::string::npos)
                end = text.size();
            if (start > 0) {
                SceneRun br;
                br.text = "\n";
                br.color = baseColor;
                br.colored = baseColor.empty() ? "" : "1";
                out.push_back(std::move(br));
            }
            for (SceneRun& run : ParseFormatRuns(text.substr(start, end - start), baseColor, 1.0f))
                out.push_back(std::move(run));
            start = end + 1;
        }
        return out;
    }

    namespace {
        template <class Fn> bool AnyNode(const std::vector<SceneNode>& nodes, const Fn& fn) {
            for (const SceneNode& n : nodes)
                if (fn(n) || AnyNode(n.children, fn))
                    return true;
            return false;
        }

        template <class Fn> bool AnyScene(const SceneDoc& doc, const Fn& fn) {
            if (AnyNode(doc.scene.nodes, fn))
                return true;
            for (const auto& [name, list] : doc.scene.lists)
                if (AnyNode(list, fn))
                    return true;
            return false;
        }

        std::string Runs(const std::vector<SceneRun>& runs) {
            std::string out;
            for (const SceneRun& r : runs)
                out += r.text;
            return out;
        }

        void DumpNodes(const std::vector<SceneNode>& nodes, int depth, std::string& out) {
            for (const SceneNode& n : nodes) {
                out += std::string(static_cast<size_t>(depth) * 2, ' ');
                out += "kind=" + std::to_string(n.kind);
                if (!n.id.empty())
                    out += " id=" + n.id;
                if (const auto* slot = std::get_if<SlotRef>(&n.target))
                    out += " slot=" + std::to_string(static_cast<int>(slot->part)) + ":" +
                           std::to_string(slot->index);
                else if (const auto* control = std::get_if<ControlRef>(&n.target))
                    out += " control=" + std::to_string(static_cast<int>(control->kind)) + ":" +
                           std::to_string(control->index);
                if (!n.cls.empty())
                    out += " cls=" + n.cls;
                out += " x=" + SceneNumber(n.x) + " y=" + SceneNumber(n.y) + " w=" + SceneNumber(n.w) +
                       " h=" + SceneNumber(n.h) + " z=" + n.z;
                if (!n.src.empty())
                    out += " src=" + n.src;
                if (!n.key.empty())
                    out += " key=" + n.key;
                const std::pair<const char*, const std::string*> attributes[] = {{"uv", &n.uv},
                                                                                 {"nine", &n.nine},
                                                                                 {"tiled", &n.tiled},
                                                                                 {"tilescale", &n.tileScale},
                                                                                 {"clip", &n.clipDirection},
                                                                                 {"tint", &n.tint},
                                                                                 {"alpha", &n.alpha},
                                                                                 {"keep", &n.keep},
                                                                                 {"base_size", &n.baseSize},
                                                                                 {"glint", &n.glint},
                                                                                 {"snd", &n.snd},
                                                                                 {"vol", &n.vol},
                                                                                 {"pit", &n.pit},
                                                                                 {"decorator", &n.decorator}};
                for (const auto& [name, value] : attributes)
                    if (!value->empty())
                        out += std::string(" ") + name + "=" + *value;
                if (n.bilinear)
                    out += " bilinear=1";
                if (n.grayscale)
                    out += " grayscale=1";
                if (n.kind == SceneNode::Text)
                    out += " font=" + n.family + " size=" + SceneNumber(n.size) +
                           " line=" + SceneNumber(n.lineHeight) + " align=" + n.align + " color=" + n.color;
                if (n.kind == SceneNode::Rect)
                    out += " color=" + n.color;
                if (n.kind == SceneNode::Slider)
                    out += " knob=" + SceneNumber(n.knob);
                if (!n.runs.empty())
                    out += " text=" + Runs(n.runs);
                out += "\n";
                DumpNodes(n.children, depth + 1, out);
            }
        }
    }

    bool SceneHasId(const SceneDoc& doc, const std::string& id, bool prefix) {
        return AnyScene(doc, [&](const SceneNode& n) {
            return prefix ? n.id.starts_with(id) : n.id == id;
        });
    }

    bool SceneHasTarget(const SceneDoc& doc, const SceneTarget& target) {
        return AnyScene(doc, [&](const SceneNode& n) {
            return n.target == target;
        });
    }

    bool SceneHasText(const SceneDoc& doc, const std::string& needle) {
        return AnyScene(doc, [&](const SceneNode& n) {
            return Runs(n.runs).find(needle) != std::string::npos;
        });
    }

    std::string DumpScene(const SceneDoc& doc) {
        std::string out = "scene\n";
        DumpNodes(doc.scene.nodes, 0, out);
        for (const auto& [name, list] : doc.scene.lists) {
            out += "list " + name + "\n";
            DumpNodes(list, 1, out);
        }
        return out;
    }
}
