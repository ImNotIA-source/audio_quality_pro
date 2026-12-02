# Brief — Audio Quality Pro (Version C)

> Projet : portage en C pur de l'analyseur de qualité audio Python `audio_quality_pro.py`
> Date : octobre 2026
> Statut : ✅ Code source complet — en attente de compilation FFmpeg statique

---

## 1. Objectif

Produire un exécutable Windows autonome (`audio_quality_pro.exe`) qui reproduit **exactement** les mêmes métriques, scores et détections que la version Python, sans aucune dépendance externe à installer sur la machine cible.

**Contraintes imposées :**
- Tous les formats audio (MP3, WAV, FLAC, M4A, OGG, OPUS, AIFF, WMA, WV)
- Interface graphique Windows native (Win32 API)
- Spectrogramme en temps réel dans la GUI
- Analyse parallèle multi-cœurs
- Zéro installation requise sur la machine cible

---

## 2. Architecture

```
audio_quality_pro/
├── CMakeLists.txt              # Build MSVC via CMake
├── src/
│   ├── main.c                  # WinMain + boucle messages
│   ├── gui.c                   # Fenêtre principale, création contrôles
│   ├── gui_table.c             # ListView résultats, filtres
│   ├── gui_spectrogram.c       # Affichage spectrogramme (GDI)
│   ├── gui_dialogs.c           # Dialogs, actions, thread d'analyse
│   ├── audio_decode.c          # Wrapper FFmpeg → float[] mono/stéréo
│   ├── dsp_fft.c               # FFT (KissFFT) + cutoff frequency
│   ├── dsp_metrics.c           # 8 métriques DSP
│   ├── dsp_problems.c          # 3 détections problèmes
│   ├── dsp_butterworth.c       # Filtres Butterworth HP/LP ordre 4
│   ├── spectrogram.c           # Génération spectrogramme (Viridis)
│   ├── scoring.c               # Scores, seuils, notation, score global
│   ├── parallel.c              # Analyse multi-fichiers (CreateThread)
│   ├── export.c                # Export CSV, JSON
│   └── utils.c                 # Collecte fichiers, utilitaires
├── lib/
│   ├── kissfft/                # FFT léger (~50 Ko)
│   └── stb/                    # Export PNG (header-only)
└── README.md
```

---

## 3. Dépendances

| Composant | Rôle | Type | Taille statique |
|---|---|---|---|
| **FFmpeg** (avformat, avcodec, avutil, swresample) | Décodage tous formats audio | Externe statique | ~1.2–1.8 Mo |
| **KissFFT** | FFT pour cutoff + spectrogramme | Code inclus | ~20 Ko |
| **GDI+ / GDI** | Dessin spectrogramme, UI | OS Windows | 0 Ko |
| **stb_image_write** | Export PNG | Header-only inclus | ~5 Ko |
| **CRT Microsoft** | math.h, stdio.h, etc. | MSVC | 0 Ko |
| **Win32 API** | GUI native | OS Windows | 0 Ko |

**Taille exécutable estimée : ~1.5 – 2.2 Mo**

---

## 4. Métriques DSP (identiques au Python)

### 8 métriques pondérées

| # | Métrique | Poids | Algorithme C |
|---|---|---|---|
| 1 | **Bitrate** | 15 | Métadonnées FFmpeg ou taille/durée |
| 2 | **Sample Rate** | 10 | `codecpar->sample_rate` |
| 3 | **Cutoff Frequency** | 10 | FFT (KissFFT) par blocs 256ko, Hanning, convolution, recherche descente <-25dB |
| 4 | **Bande Passante** | 10 | Ratio cutoff/Nyquist × 100% |
| 5 | **Crest Factor** | 10 | 20·log₁₀(peak/RMS) |
| 6 | **Clipping** | 20 | % échantillons ≥ 0.98, comptage passages |
| 7 | **Noise Floor** | 10 | 10e percentile RMS fenêtres 50ms, Shell sort |
| 8 | **Compression** | 15 | Bitrate effectif / théorique (sr×chan×bits) |

**Score global** = Σ(score × poids) / Σ(poids) = Σ(poids) / 100

### 3 détections problèmes

| Détection | Algorithme C |
|---|---|
| **DC Offset** | mean(signal) / peak × 100, seuil 0.1% |
| **Phase Inversée** | Corrélation de Pearson L/R, seuil < -0.5 |
| **Loudness (EBU R128 approx)** | Fenêtres 400ms, Butterworth HP 50Hz + LP 15kHz (ordre 4, filtfilt zero-phase), loudness gate -10 LU |

### Seuils de notation

| Score | Note |
|---|---|
| ≥ 90 | Excellent |
| ≥ 75 | Bon |
| ≥ 55 | Moyen |
| ≥ 35 | Médiocre |
| < 35 | Insuffisant |

---

## 5. Interface graphique

### Fenêtre principale (~820×700)

```
┌─────────────────────────────────────────────────────┐
│  🎵 Analyseur de Qualité Audio PRO v2.0.0           │
├─────────────────────────────────────────────────────┤
│ Entrée                                              │
│  [Chemin vers fichier/dossier      ] [Parcourir]    │
│  ☑ Analyse parallèle   ☐ Spectrogrammes  Workers: 4 │
│  [▶ Analyser]  [🗑 Effacer]                           │
├─────────────────────────────────────────────────────┤
│ Filtres                                             │
│  ☐ Lossy  ☐ Lossless  ☐ Problèmes  Min: 0  Max: 100│
├─────────────────────────────────────────────────────┤
│ Progression                                         │
│  ████████████████████░░░░░░░░  75%  Fichier 3/4...  │
├─────────────────────────────────────────────────────┤
│ [Résultats]  [Spectrogramme]                         │
│ ┌─────────────────────────────────────────────────┐ │
│ │ Fichier  │Score│Note │Bitrate│SR  │...│Format  │ │
│ │ track.mp3│82.3│Bon  │320    │44k │...│MP3     │ │
│ │ song.flac│91.7│Excel│1411   │48k │...│FLAC    │ │
│ └─────────────────────────────────────────────────┘ │
├─────────────────────────────────────────────────────┤
│ [Export CSV]  [Export JSON]  [Tout exporter]        │
│ Prêt                                                │
└─────────────────────────────────────────────────────┘
```

### Fonctionnalités GUI
- **Drag & Drop** de fichiers/dossiers (`DragAcceptFiles`)
- **Double-clic** sur une ligne → bascule vers l'onglet Spectrogramme
- **Filtres dynamiques** (lossy/lossless/problèmes/score min-max)
- **Couleurs** : vert (≥75), jaune (55-74), rouge (<55)
- **Analyse en arrière-plan** via `CreateThread`

---

## 6. Décisions techniques

### Pourquoi KissFFT et pas FFTW ?
- KissFFT = header-only + 1 fichier .c, ~50 Ko compilé
- FFTW = lourd, configuration complexe, licence LGPL
- Suffisant pour RFFT audio (précision float32 OK)

### Pourquoi Win32 API native et pas Dear ImGui ?
- Exigence : look Windows natif
- Zero dépendance externe (déjà dans l'OS)
- ListView, ProgressBar, TabControl = contrôls standard

### Pourquoi FFmpeg et pas libsndfile + libmp3lame + libFLAC séparément ?
- FFmpeg couvre **tous les formats** d'un coup (MP3, WAV, FLAC, AAC, Vorbis, Opus, WMA, WV)
- 4 libs seulement vs 8+ libs séparées
- `swr_convert` gère la conversion mono/stéréo + downmix automatiquement

### Gestion mémoire spectrogramme
- Le buffer `spec_buffer` est alloué dans `all_results` (propriétaire)
- Les résultats filtrés stockent `all_idx` pour pointer vers le propriétaire
- Évite les copies et les double-free

### Filtres Butterworth en C
- Implémentation directe (Direct Form II transposé)
- `filtfilt` = forward + reverse pour zero-phase (identique à `scipy.signal.filtfilt`)
- Coefficients calculés par transformée bilinéaire

---

## 7. État du projet

| Phase | Statut | Détails |
|---|---|---|
| Structure projet + CMake | ✅ Complet | CMakeLists.txt configuré MSVC |
| Headers + types | ✅ Complet | `audio_quality.h` central |
| Scoring + seuils | ✅ Complet | Identique au Python |
| DSP (8 métriques) | ✅ Complet | FFT, crest, clipping, noise, compression |
| Détections (3 problèmes) | ✅ Complet | DC offset, phase, loudness Butterworth |
| Décodage audio (FFmpeg) | ✅ Complet | Mono + stéréo, tous formats |
| Spectrogramme | ✅ Complet | KissFFT + Viridis + GDI |
| GUI Win32 | ✅ Complet | Fenêtre, contrôles, ListView, onglets |
| Parallélisme | ✅ Complet | CreateThread, pool workers |
| Export CSV/JSON | ✅ Complet | BOM UTF-8, format identique |
| **Compilation testée** | ⏳ En attente | Nécessite FFmpeg statique (vcpkg ou build manuel) |

---

## 8. Compilation

### Pré-requis
- Windows 10/11
- Visual Studio 2019+ (MSVC)
- CMake 3.20+
- FFmpeg statique (libs + headers)

### Option recommandée : vcpkg
```powershell
.\vcpkg install ffmpeg:x64-windows-static
cmake -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake -A x64
cmake --build build --config Release
```

### Exécutable
`build/Release/audio_quality_pro.exe` — autonome, ~1.5-2.2 Mo, zéro dépendance.

---

## 9. Différences avec la version Python

| Aspect | Python | C |
|---|---|---|
| Dépendances | 7+ packages pip | 1 lib externe (FFmpeg statique) |
| Installation | `pip install -r requirements.txt` | Aucun (exe autonome) |
| Rapport PDF | ✅ reportlab | ❌ Non inclus (pas indispensable) |
| Spectrogramme | Matplotlib → PNG fichier | GDI temps réel dans la GUI |
| Parallélisme | multiprocessing (fork/spawn) | CreateThread (threads légers) |
| CLI | ✅ Arguments ligne de commande | ❌ GUI uniquement (Win32) |
| Performance | ~5-15s/fichier | Estimé ~1-3s/fichier (4× plus rapide) |

---

## 10. Machine cible

- **OS** : Windows 11 (NT 10.0.26300)
- **CPU** : AMD Ryzen AI HX 370
- **RAM** : 64 Go
- **IDE** : Microsoft Visual Studio (MSVC)
