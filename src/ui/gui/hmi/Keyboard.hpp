#pragma once
#include "Network.hpp"
#include <touchgfx/events/ClickEvent.hpp>
#include <touchgfx/events/DragEvent.hpp>
#include <touchgfx/widgets/Widget.hpp>

namespace ui::gui::hmi
{
    class Presenter;

    // The full key grid shares one touch target widget. Key bounds drive painting and hit testing.
    class Keyboard final : public touchgfx::Widget
    {
      public:
        Keyboard() { setTouchable(true); }
        void configure(Presenter& presenter, KeyboardLayer layer, std::uint32_t editor_revision);
        void draw(const touchgfx::Rect& area) const override;
        touchgfx::Rect getSolidRect() const override { return {}; }
        void handleClickEvent(const touchgfx::ClickEvent& event) override;
        void handleDragEvent(const touchgfx::DragEvent& event) override;

      private:
        char keyAt(std::int16_t x, std::int16_t y) const;
        void press(char key);
        Presenter* m_presenter{};
        KeyboardLayer m_layer{ KeyboardLayer::Lower };
        char m_pressed{};
        std::uint32_t m_editorRevision{};
    };
}
