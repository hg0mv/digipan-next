# PskDX protocol specification (v1) – public, no encryption

Audio, 8 kHz sample rate, single carrier, differential BPSK (DBPSK), one bit = phase reversal (1) or none (0).
Pulse shape: amplitude interpolates between symbols with raised cosine a(u)=a0(1+cos πu)/2+a1(1−cos πu)/2, u∈[0,1] over one symbol.
Modes: DX = 15.625 baud (512 samples/symbol), DX-deep = 7.8125 baud (1024 samples/symbol).

Transmission = preamble (127 differential bits, m-sequence x^7+x^6+1, LFSR start 0x7F, bit=LSB, '1' bit → reversal) + frames + 2 zero symbols + ramp-down.
Frame = 344 differential bits: 32 sync bits (m-sequence x^5+x^3+1, start 0x1F, plus a final 0) followed by 312 data bits.
Payload per frame: 12 characters (7-bit ASCII, NUL padded) + CRC-12 (poly 0x80F) = 96 bits, + 8 zero tail bits → 104 steps.
FEC: convolutional rate 1/3, K=9, polynomials (octal) 557, 663, 711 (MSB = newest bit). 312 coded bits are block-permuted by a fixed pseudo-random interleaver, then XORed with a whitening LFSR (x^15+x^14+1, seed 0x4A80).
Reference implementation: pskdx.c (tables in dx_init()). Required SNR for 10% frame error (AWGN, 2500 Hz): ≈ −22 dB (DX), ≈ −25 dB (DX-deep).
