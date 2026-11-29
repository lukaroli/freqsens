# freqsens

Freqsens tracks the strength of selected frequencies in a signal over time. It serves a similar purpose to the short-time Fourier transform (STFT) and processes samples as they arrive using a bank of I/Q demodulators.

Each demodulator mixes the input with a complex oscillator to shift its target frequency to zero. It low-pass filters the in-phase (I) and quadrature (Q) components, then takes the magnitude of the filtered result to estimate the signal strength near that frequency. The filter bandwidth controls how well the algorithm separates nearby frequencies and how quickly it responds to changes.

## Repo structure

```
/ref - python library that contains the reference implementation of the algorithm
/doc - documentation
/src - optimized c implementation
/test - test the optimized against the reference implementation
```