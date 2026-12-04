#include "Keyboard.hpp"
#include "Presenter.hpp"
#include "Widgets.hpp"

namespace ui::gui::hmi
{
    namespace
    {
        using Rows = std::array<std::string_view, 4>;
        constexpr Rows LOWER{ "1234567890", "qwertzuiop", "asdfghjkl", "yxcvbnm,.-" };
        constexpr Rows UPPER{ "1234567890", "QWERTZUIOP", "ASDFGHJKL", "YXCVBNM,.-" };
        constexpr Rows SYMBOLS{ "1234567890", "!\"#$%&'()*+", ",-./:;<=>?@", "[\\]^_`{|}~" };
        constexpr int KEY_HEIGHT{ 56 }, GAP{ 6 };

        constexpr const Rows& rows(KeyboardLayer layer)
        {
            switch (layer) {
                case KeyboardLayer::Upper:
                    return UPPER;
                case KeyboardLayer::Symbols:
                    return SYMBOLS;
                default:
                    return LOWER;
            }
        }

        template<class F>
        void for_each_key(KeyboardLayer layer, int width, const F& visit)
        {
            const auto& layout{ rows(layer) };
            const int columns{ layer == KeyboardLayer::Symbols ? 11 : 10 };
            const int key_width{ ((width + GAP) / columns) - GAP };
            for (std::size_t row{}; row < layout.size(); ++row) {
                const int row_width{ (int(layout[row].size()) * (key_width + GAP)) - GAP };
                int x{ (width - row_width) / 2 };
                for (char key : layout[row]) {
                    visit(key,
                          touchgfx::Rect{ static_cast<std::int16_t>(x),
                                          static_cast<std::int16_t>(row * (KEY_HEIGHT + GAP)),
                                          static_cast<std::int16_t>(key_width),
                                          KEY_HEIGHT });
                    x += key_width + GAP;
                }
            }
        }
    }

    void Keyboard::configure(Presenter& presenter, KeyboardLayer layer, std::uint32_t editor_revision)
    {
        m_presenter = &presenter;
        if (layer != m_layer || editor_revision != m_editorRevision) {
            m_layer = layer;
            m_editorRevision = editor_revision;
            m_pressed = 0;
            invalidate();
        }
    }

    void Keyboard::draw(const touchgfx::Rect& area) const
    {
        Panel panel{};
        ControlLabel label{ true };
        label.style(Typography::Caption, touchgfx::CENTER);
        label.setColor(theme::TEXT);
        panel.radius = theme::CONTROL_RADIUS;
        panel.border = theme::CONTROL_BORDER;
        const auto origin{ getAbsoluteRect() };
        for_each_key(m_layer, getWidth(), [&](char key, touchgfx::Rect bounds) {
            auto damage{ bounds & area };
            if (damage.isEmpty()) {
                return;
            }
            damage.x = static_cast<std::int16_t>(damage.x - bounds.x);
            damage.y = static_cast<std::int16_t>(damage.y - bounds.y);
            bounds.x = static_cast<std::int16_t>(bounds.x + origin.x);
            bounds.y = static_cast<std::int16_t>(bounds.y + origin.y);
            panel.setPosition(bounds.x, bounds.y, bounds.width, bounds.height);
            panel.color = key == m_pressed ? theme::PRESSED : theme::CONTROL;
            panel.draw(damage);
            label.setPosition(bounds.x, bounds.y, bounds.width, bounds.height);
            const std::array<char, 2> caption{ key, 0 };
            label.text(caption.data());
            const auto inset{ static_cast<std::int16_t>((bounds.height - label.getTextHeight()) / 2) };
            label.setY(static_cast<std::int16_t>(bounds.y + inset));
            damage.y = static_cast<std::int16_t>(damage.y - inset);
            damage &= touchgfx::Rect{ 0, 0, bounds.width, label.getTextHeight() };
            if (!damage.isEmpty()) {
                label.draw(damage);
            }
        });
    }

    char Keyboard::keyAt(std::int16_t x, std::int16_t y) const
    {
        char result{};
        for_each_key(m_layer, getWidth(), [&](char key, const touchgfx::Rect& bounds) {
            if (bounds.intersect(x, y)) {
                result = key;
            }
        });
        return result;
    }

    void Keyboard::press(char key)
    {
        if (key == m_pressed) {
            return;
        }
        const auto previous{ m_pressed };
        m_pressed = key;
        for_each_key(m_layer, getWidth(), [&](char character, touchgfx::Rect bounds) {
            if (character == previous || character == key) {
                invalidateRect(bounds);
            }
        });
    }

    void Keyboard::handleClickEvent(const touchgfx::ClickEvent& event)
    {
        const char key{ keyAt(event.getX(), event.getY()) };
        if (event.getType() == touchgfx::ClickEvent::PRESSED) {
            press(key);
        }
        else {
            const bool commit{ event.getType() == touchgfx::ClickEvent::RELEASED && key && m_pressed == key };
            press(0);
            if (commit && m_presenter) {
                m_presenter->key(key);
            }
        }
    }

    void Keyboard::handleDragEvent(const touchgfx::DragEvent& event)
    {
        if (m_pressed && keyAt(event.getNewX(), event.getNewY()) != m_pressed) {
            press(0);
        }
    }
}
