#ifndef LEOPARD_LAFCORE_HPP
#define LEOPARD_LAFCORE_HPP

#include <functional>

#include "LafMessage.hpp"

namespace leopard {

// Minimal ABI declaration of leopard::LafCore (firmware liblaf-core).
//
// Reverse engineered from the firmware binaries (EngineeringMode, AppClock):
// LafCore is a stateless marker object used to register LAF handlers. Its
// constructor/destructor never touch the object itself, so the exact object
// size does not matter at runtime. A single reserved pointer keeps
// sizeof(LafCore) == 4, matching the stack layout observed in EngineeringMode
// (LafCore at sp+8, QGuiApplication at sp+12). It is never read by the app.
//
// Exported symbols used (firmware liblaf-core.so.2.0.0):
//
//   LafCore(int, char**)  -> _ZN7leopard7LafCoreC1EiPPc
//   ~LafCore()            -> _ZN7leopard7LafCoreD1Ev
//   SetOnInitializeHandler(std::function<bool(LafMessage const&)>)
//                          -> _ZN7leopard7LafCore22SetOnInitializeHandlerESt8functionIFbRKNS_10LafMessageEEE
//   SetOnRelaunchHandler(std::function<void(LafMessage const&)>)
//                          -> _ZN7leopard7LafCore20SetOnRelaunchHandlerESt8functionIFvRKNS_10LafMessageEEE
class LafCore {
public:
    LafCore(int argc, char** argv);
    ~LafCore();

    void SetOnInitializeHandler(std::function<bool(LafMessage const&)> handler);
    void SetOnRelaunchHandler(std::function<void(LafMessage const&)> handler);

private:
    void* _reserved;
};

} // namespace leopard

#endif // LEOPARD_LAFCORE_HPP
