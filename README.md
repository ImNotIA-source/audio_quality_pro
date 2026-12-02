# Audio Quality Pro — Version C

Analyseur de qualité audio professionnel en C pur, compilable sous Windows avec Visual Studio (MSVC).

## Fonctionnalités

- **8 métriques DSP** : bitrate, sample rate, cutoff frequency, bande passante, crest factor, clipping, noise floor, compression ratio
- **3 détections problèmes** : DC offset, phase inversée, loudness (EBU R128 approx)
- **Score global pondéré** avec notation (Excellent / Bon / Moyen / Médiocre / Insuffisant)
- **Spectrogramme temps réel** avec colormap Viridis
- **Interface graphique Windows native** (Win32 API)
- **Analyse parallèle** multi-cœurs
- **Export CSV et JSON**
- **Drag & Drop** de fichiers

## Formats supportés

MP3, WAV, FLAC, M4A (AAC), OGG/Vorbis, OPUS, AIFF, WMA, WavPack

## Pré-requis

- **Windows 10/11**
- **Visual Studio 2019+** (avec CMake et outils C++)
- **CMake 3.20+**
- **FFmpeg statique** (libs + headers)

## Installation de FFmpeg (statique)

### Option 1 : vcpkg (recommandé)

```powershell
# Installer vcpkg si pas déjà fait
git clone https://github.com/microsoft/vcpkg.git
cd vcpkg
.\bootstrap-vcpkg.bat

# Installer FFmpeg
.\vcpkg install ffmpeg:x64-windows-static

# Configurer CMake avec vcpkg
cd <projet>/audio_quality_pro
cmake -B build -DCMAKE_TOOLCHAIN_FILE=<chemin_vcpkg>/scripts/buildsystems/vcpkg.cmake
```

### Option 2 : Build manuel FFmpeg

```powershell
# Cloner et compiler FFmpeg en statique
git clone --depth 1 https://github.com/FFmpeg/FFmpeg.git
cd FFmpeg
cmake -B build -DBUILD_SHARED_LIBS=OFF ^
      -DBUILD_EXAMPLES=OFF -DBUILD_TESTS=OFF ^
      -DENABLE_AVDEVICE=OFF -DENABLE_AVFILTER=OFF ^
      -DENABLE_POSTPROC=OFF -DENABLE_SWSCALE=OFF ^
      -DENABLE_GPL=OFF
cmake --build build --config Release
cmake --install build

# Pointer FFmpeg_ROOT dans CMake
cmake -B build -DFFmpeg_ROOT=<chemin_install_ffmpeg>
```

## Compilation

```powershell
cd audio_quality_pro

# Configuration
cmake -B build -A x64

# Compilation
cmake --build build --config Release

# L'exécutable est dans build/Release/audio_quality_pro.exe
```

## Architecture

```
audio_quality_pro/
├── CMakeLists.txt
├── src/
│   ├── main.c              # WinMain, boucle messages
│   ├── gui.c               # Fenêtre principale, contrôles
│   ├── gui_table.c         # ListView résultats, filtres
│   ├── gui_spectrogram.c   # Affichage spectrogramme GDI
│   ├── gui_dialogs.c       # Dialogs, actions, thread analyse
│   ├── audio_decode.c      # Wrapper FFmpeg → float[]
│   ├── dsp_fft.c           # FFT (KissFFT), cutoff frequency
│   ├── dsp_metrics.c       # 8 métriques DSP
│   ├── dsp_problems.c      # 3 détections problèmes
│   ├── dsp_butterworth.c   # Filtres Butterworth HP/LP
│   ├── spectrogram.c       # Génération spectrogramme PNG
│   ├── scoring.c           # Scores, notation, seuils
│   ├── parallel.c          # Analyse multi-fichiers threads
│   ├── export.c            # Export CSV, JSON
│   └── utils.c             # Utilitaires, collecte fichiers
└── lib/
    ├── kissfft/            # FFT léger (~50Ko)
    └── stb/                # Export PNG (header-only)
```

## Métriques et scoring

Identique à `audio_quality_pro.py` :

| Métrique | Poids | Algorithme |
|---|---|---|
| Bitrate | 15 | Métadonnées FFmpeg |
| Sample Rate | 10 | Métadonnées FFmpeg |
| Cutoff Frequency | 10 | FFT blocs 256ko, Hanning, convolution |
| Bandwidth | 10 | Ratio cutoff/Nyquist |
| Crest Factor | 10 | 20·log₁₀(peak/RMS) |
| Clipping | 20 | % échantillons ≥ 0.98 |
| Noise Floor | 10 | 10e percentile RMS 50ms |
| Compression | 15 | Bitrate effectif / théorique |

**Score global** = Σ(score × poids) / Σ(poids)

## Licence

Même licence que le projet Python original (**MIT**, voir [LICENSE](LICENSE)).

Les bibliothèques tierces (FFmpeg, KissFFT, stb_image_write, colormaps) et
leurs licences sont documentées dans [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
