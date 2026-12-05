#pragma once
#include "runtime/synchronization/Notification.hpp"
#include <stop_token>
namespace touchgfx
{
    class OSWrappers;
}
namespace ui::gui::os
{
    // Construct before the TouchGFX engine members; destruction runs after them
    // and also releases synchronization when engine construction throws.
    class Session
    {
      public:
        explicit Session(std::stop_token stop);
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;
        Session(Session&&) = delete;
        Session& operator=(Session&&) = delete;

      private:
        friend class touchgfx::OSWrappers;
        void wait(runtime::Notification& event) const;
        // TouchGFX also signals these from ISRs and can give an already
        // available framebuffer. Each event retains at most one pending signal.
        runtime::Notification m_framebuffer, m_vsync;
        std::stop_token m_stop;
    };
}
