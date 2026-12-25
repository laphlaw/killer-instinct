# Native DCS decoder, N64 copy

The N64 game compiles these four files. The desktop and the N64 component ROMs
compile [third_party/dcs](../../../../third_party/dcs/README.md).

Upstream: https://github.com/mjrgh/DCSExplorer/tree/99ce1c3474c75c1702d8b764cd5f8c446599f73d/DCSDecoder
Copyright Michael J Roberts; BSD 3-clause, see LICENSE.txt.

These files start from `third_party/dcs`, which has its own changes from
upstream. `PlatformSpecific.h` is the same for both and stays there.
To see what the N64 changes, run this from the repository root:

```sh
git diff --no-index third_party/dcs platform/n64/third_party/dcs
```

| Change | File |
| --- | --- |
| Game signatures are compared without `std::regex`, so their parentheses are removed | `DCSDecoder.cpp` |
| `GetNextSamples` returns several samples at once | `DCSDecoder.cpp`, `DCSDecoder.h` |
| Command, data port and loop queue nodes come from a fixed pool | `DCSDecoder.h`, `DCSDecoderNative.h` |
| The inverse transform runs on the RSP, and mixing levels for the next frame are prepared while it runs. Its buffer is aligned for that | `DCSDecoderNative.cpp`, `DCSDecoderNative.h` |
| Prepared VADPCM and log PCM voices replace decoding where they are available | `DCSDecoderNative.cpp` |
| Compressed input is read from audio cache pages directly, and some Boxing Gym and spectral data from prepared tables | `DCSDecoderNative.cpp` |
| Output honors the audio quality's sample stride | `DCSDecoderNative.cpp` |

Make a decoder fix in both places. Upstream formatting is kept to keep the
difference small.
