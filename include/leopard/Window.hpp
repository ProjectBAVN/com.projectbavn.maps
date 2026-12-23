#ifndef LEOPARD_WINDOW_HPP
#define LEOPARD_WINDOW_HPP

#include <string>

namespace leopard {

// Minimal ABI declaration of leopard::Window (firmware liblaf-window).
//
// Reverse engineered from the firmware binaries (EngineeringMode, AppClock,
// AppCamera): a Window stores a single Pimpl* (sizeof(Window) == 4), the
// Pimpl (0xe8 bytes) is allocated on the heap by the firmware constructor.
// The reference apps allocate the Window with operator new(4) and keep it for
// the whole application lifetime.
//
// Exported symbols used (firmware liblaf-window.so):
//
//   Window(unsigned int)     -> _ZN7leopard6WindowC1Ej
//   ~Window()                -> _ZN7leopard6WindowD1Ev
//   setType(std::string const&)
//                            -> _ZN7leopard6Window7setTypeERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE
//   setState(State)          -> _ZN7leopard6Window8setStateENS0_5StateE
//   requestShow(unsigned long long)
//                            -> _ZN7leopard6Window11requestShowEy
//   requestHide(unsigned long long)
//                            -> _ZN7leopard6Window11requestHideEy
//   setScreen(unsigned int)  -> _ZN7leopard6Window9setScreenEj
//   move(int, int)           -> _ZN7leopard6Window4moveEii
//   setPanelVisibleInFullscreen(bool)
//                            -> _ZN7leopard6Window27setPanelVisibleInFullscreenEb
class Window {
public:
    // Window state. Only the numeric values are ABI-relevant; they are sent
    // verbatim to the window server. Values observed in firmware apps:
    //   NORMAL  = 0  (AppClock, AppCamera)
    //   SHOW    = 2  (EngineeringMode, a full-screen diagnostic app)
    // Both produce a visible window on the firmware.
    enum State {
        NORMAL = 0,
        SHOW   = 2
    };

    explicit Window(unsigned int surfaceId);
    ~Window();

    void setType(std::string const& type);
    void setState(State state);
    bool requestShow(unsigned long long requestId);
    bool requestHide(unsigned long long requestId);
    void setScreen(unsigned int screen);
    void move(int x, int y);
    void setPanelVisibleInFullscreen(bool visible);

private:
    void* _pimpl;
};

} // namespace leopard

#endif // LEOPARD_WINDOW_HPP
