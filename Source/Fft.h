#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

namespace spectral
{
/** Complex radix-2 FFT in double precision for offline work. Not for the audio thread.

    Iterative decimation in time with a bit reversal table and a twiddle table that are built once in the
    constructor. Every twiddle is computed directly from its own angle (no recurrence), so the error does not
    grow with the size. forward uses exp (-2 pi i k n / N) without scaling, inverse uses the conjugate twiddles
    and scales by 1 / N.
*/
class Fft
{
public:
    explicit Fft (int order)
    {
        if (order < 1 || order > 22)
            throw std::invalid_argument ("spectral::Fft: order must be 1 to 22");

        n = (size_t) 1 << order;

        twiddle.resize (n / 2);
        for (size_t k = 0; k < n / 2; ++k)
        {
            const double angle = -6.283185307179586476925286766559 * (double) k / (double) n;
            twiddle[k] = { std::cos (angle), std::sin (angle) };
        }

        reversed.resize (n);
        for (size_t i = 0; i < n; ++i)
        {
            size_t r = 0;
            for (int b = 0; b < order; ++b)
                r |= ((i >> b) & 1u) << (order - 1 - b);
            reversed[i] = (unsigned) r;
        }
    }

    int size() const noexcept { return (int) n; }

    /** In place, no scaling. */
    void forward (std::complex<double>* data) const noexcept { transform (data, false); }

    /** In place, scaled by 1 / size. */
    void inverse (std::complex<double>* data) const noexcept
    {
        transform (data, true);
        const double scale = 1.0 / (double) n;
        for (size_t i = 0; i < n; ++i)
            data[i] *= scale;
    }

private:
    size_t n = 0;
    std::vector<std::complex<double>> twiddle;
    std::vector<unsigned> reversed;

    void transform (std::complex<double>* data, bool conjugate) const noexcept
    {
        for (size_t i = 0; i < n; ++i)
            if (i < reversed[i])
                std::swap (data[i], data[reversed[i]]);

        for (size_t half = 1, stride = n / 2; half < n; half <<= 1, stride >>= 1)
        {
            for (size_t start = 0; start < n; start += 2 * half)
            {
                for (size_t k = 0; k < half; ++k)
                {
                    // Plain real arithmetic: std::complex multiplication may take the slow path for NaN and infinity.
                    const double wr = twiddle[k * stride].real();
                    const double wi = conjugate ? -twiddle[k * stride].imag() : twiddle[k * stride].imag();
                    std::complex<double>& a = data[start + k];
                    std::complex<double>& b = data[start + k + half];
                    const double vr = b.real() * wr - b.imag() * wi;
                    const double vi = b.real() * wi + b.imag() * wr;
                    b = { a.real() - vr, a.imag() - vi };
                    a = { a.real() + vr, a.imag() + vi };
                }
            }
        }
    }
};
} // namespace spectral
