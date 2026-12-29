#pragma once
#include "client/screen/screens/forms/FormScreen.hpp"
#include "client/ui/Scrollbar.hpp"

namespace perlin::ui {
    bool ParseDdui(const DduiScreen& screen, const json::Value& root, FormModel& model);
    json::Value DduiControlValue(const FormElement& e);
    json::Value DduiClickValue(const FormElement& button);
    Scrollbar FallbackFormScrollbar(int guiW, float contentHeight, float viewHeight, float scroll);
    std::string FormatFormNumber(double v);
    /// Slider label number as Bedrock prints it: the shortest text of the float, "4" and not "4.0".
    std::string FormSliderText(double v);
}
