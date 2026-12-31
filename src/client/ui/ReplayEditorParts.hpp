#pragma once
#include "client/ui/ReplayControls.hpp"
#include "client/ui/ReplayKit.hpp"
#include "util/TextMetrics.hpp"

#include <string>
#include <vector>

namespace perlin::ui {
    // Draws the parts of the editor and remembers where they can be pressed.
    struct EditorCanvas {
        SceneBuilder d;
        std::vector<EditorHit>& hits;

        void Hit(const std::string& id, float x, float y, float w, float h) {
            if (w > 0 && h > 0)
                hits.push_back({id, x, y, w, h});
        }
        void Button(const std::string& id, float x, float y, float w, float h, const std::string& label,
                    const studio::ButtonLook& look = {}) {
            studio::Button(d, id, x, y, w, h, label, look);
            if (!look.off)
                Hit(id, x, y, w, h);
        }
        void Field(const std::string& id, float x, float y, float w, float h, const std::string& value,
                   bool open, const studio::Glyph* glyph = nullptr) {
            studio::Field(d, id, x, y, w, h, value, open, glyph);
            Hit(id, x, y, w, h);
        }
    };

    inline float EditorTextWidth(const std::string& text) {
        return static_cast<float>(text::DefaultTextWidth(text));
    }

    // What a button or a choice of the editor looks like, null for those without a picture.
    const studio::Glyph* EditorGlyph(const std::string& id);
    void DrawEditorDock(EditorCanvas& c, const EditorModel& m, const EditorLayout& l);
}
