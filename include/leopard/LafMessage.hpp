#ifndef LEOPARD_LAFMESSAGE_HPP
#define LEOPARD_LAFMESSAGE_HPP

#include <string>

namespace leopard {

// Minimal ABI declaration of leopard::LafMessage (firmware liblaf-core).
//
// The firmware headers are not published, so this header only declares the
// accessors used by custom applications. The mangled names below were
// extracted from the firmware binaries and MUST stay unchanged:
//
//   GetVisible      -> _ZNK7leopard10LafMessage10GetVisibleEv
//   GetRequestId    -> _ZNK7leopard10LafMessage12GetRequestIdEv
//   GetScreenId     -> _ZNK7leopard10LafMessage11GetScreenIdEv
//   GetAppId        -> _ZNK7leopard10LafMessage8GetAppIdB5cxx11Ev
//   GetWindowType   -> _ZNK7leopard10LafMessage12GetWindowTypeB5cxx11Ev
//   GetRequester    -> _ZNK7leopard10LafMessage12GetRequesterB5cxx11Ev
//
// A custom application only ever receives a LafMessage by const reference
// (from SetOnInitializeHandler / SetOnRelaunchHandler). It is never
// instantiated by the application, so no layout is required here.
class LafMessage {
public:
    bool GetVisible() const;
    unsigned long long GetRequestId() const;
    unsigned int GetScreenId() const;
    std::string GetAppId() const;
    std::string GetWindowType() const;
    std::string GetRequester() const;
};

} // namespace leopard

#endif // LEOPARD_LAFMESSAGE_HPP
