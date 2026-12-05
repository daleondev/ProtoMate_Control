#pragma once

namespace ui::reports
{
    class Archive;
}
namespace ui::cli
{
    class Parser;
    namespace reporting
    {
        void setup(Parser& parser, ui::reports::Archive& archive);
    }
}
