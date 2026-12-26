#pragma once

#include <atomic>
#include <cstdint>

namespace clipmeter
{

/** Reset chiesto dall'interfaccia ed eseguito dal thread audio, che è l'unico a
    scrivere le statistiche. Finché è in sospeso (anche ad audio fermo) chi
    legge deve considerare la misura vuota. */
class ResetRequest
{
public:
    void request() noexcept          { requested.fetch_add (1, std::memory_order_release); }
    bool isPending() const noexcept  { return done.load (std::memory_order_acquire) != requested.load (std::memory_order_acquire); }

    /** Azzera con la funzione data, se richiesto. */
    template <typename Clear>
    void perform (Clear&& clear) noexcept
    {
        const auto r = requested.load (std::memory_order_acquire);

        if (r != done.load (std::memory_order_relaxed))
        {
            clear();
            done.store (r, std::memory_order_release);
        }
    }

private:
    std::atomic<std::uint32_t> requested { 0 }, done { 0 };
};

}
