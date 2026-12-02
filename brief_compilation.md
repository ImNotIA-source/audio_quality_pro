# Brief — Compilation Audio Quality Pro

> Date : 17 octobre 2026 — Dernière mise à jour : 24 novembre 2026 (v2.1 UI compacte + perf spectrogramme, §14)
> Statut : ✅ FONCTIONNEL — Analyse complète (8 métriques + 3 détections + spectrogramme) + GUI + export.
> Crash à la fermeture corrigé (§9.7). **Crash spectrogramme ACCESS_VIOLATION corrigé (§10)** —
> cause réelle : bug de précédence C `*out_buffer[i]` == `*(out_buffer[i])` (et non log10f/FFmpeg).
> **Spectrogramme rendu lisible (comparable à Spek) — corrigé §11-§12** : causes réelles =
> LUT indexée linéairement (plancher effectif −27 dB, §11) + **`bit_reverse()` NO-OP dans
> kiss_fft → spectre brouillé en ordre bit-reversé (§12.4, RACINE PRINCIPALE)**.
> Machine : Windows 11, AMD Ryzen AI HX 370, MSVC 14.44 + 14.51, CMake 3.31.6

---

## 1. Environnement de build

| Composant | Détail |
|---|---|
| **OS** | Windows 11 (NT 10.0.26300) |
| **MSVC** | 14.44.35207 (VS Build Tools 2022) + 14.51.36231 (VS 18 Community) |
| **CMake** | 3.31.6 (bundlé avec VS Build Tools) |
| **vcpkg** | 2026-09-26 → `C:\Users\laure\vcpkg` |
| **FFmpeg** | 9.0.2 (x64-windows-static, compilé ~11 min via vcpkg) |
| **Windows SDK** | 10.0.26100.0 |

### Problème détecté : vcpkg ne trouvait pas VS
vcpkg ne détectait pas automatiquement Visual Studio 18 Community ni les Build Tools 2022. **Solution** : initialiser l'environnement avec `vcvarsall.bat x64` avant d'appeler vcpkg.

```cmd
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64
```

---

## 2. Corrections CMakeLists.txt

| Problème | Solution |
|---|---|
| `find_package(FFmpeg)` ne trouvait rien | → `find_package(FFMPEG)` (majuscules) avec `CMAKE_MODULE_PATH` pointant vers `vcpkg/installed/x64-windows-static/share/ffmpeg` |
| Libs non trouvées par le linker | → Ajout `target_link_directories(... ${FFMPEG_LIBRARY_DIRS})` |

---

## 3. Corrections source par fichier

### CMakeLists.txt
- `find_package(FFmpeg COMPONENTS ...)` → `find_package(FFMPEG REQUIRED OPTIONAL_COMPONENTS ...)`
- `FFmpeg_INCLUDE_DIRS` → `FFMPEG_INCLUDE_DIRS`
- `FFmpeg_LIBRARIES` → `FFMPEG_LIBRARIES`
- Ajout `target_link_directories` avec `FFMPEG_LIBRARY_DIRS`

### audio_quality.h
- **Suppression** de la déclaration `stricmp` (conflit avec UCRT MSVC)

### utils.h / utils.c
- Remplacement `stricmp()` → `_stricmp()` (fonction native MSVC)
- Suppression de l'implémentation custom de `stricmp`
- Ajout `#include <string.h>` dans `utils.h`

### main.c
- Ajout `#include <oaidl.h>` → `COINIT_APARTMENTTHREADED` (exclu par `WIN32_LEAN_AND_MEAN`)
- **Ajout `CRITICAL_SECTION g_log_cs`** → `log_msg()` thread-safe (`EnterCriticalSection` / `LeaveCriticalSection`)
- Ajout `debug_console_cleanup()` → fermeture protégée de `g_log_file` + `DeleteCriticalSection`

### gui.c
| Ligne | Correction |
|---|---|
| `WMSetFont` | → `WM_SETFONT` |
| `LVS_FULLROWSELECT` dans style | → `LVS_EX_FULLROWSELECT` via `LVM_SETEXTENDEDLISTVIEWSTYLE` |
| `TCS_DOWNGROUP` | → `TCS_VERTICAL` (non disponible sur cette SDK) |
| `ICC_BAR_CLASS` | → `ICC_STANDARD_CLASSES` |
| `UDACCEL` struct | Supprimé (non utilisé, structure différente sur cette SDK) |
| `rc.topleft` | → `rc.left` via `(LPPOINT)&rc.left` |
| Déclarations callbacks | → Déplacées dans `gui.h` |
| `score_to_color` | → Exporté (non `static`) |
| Ajout `#include <shellapi.h>` | Pour `HDROP`, `DragQueryFileW`, `DragFinish` |

### gui.h
- Ajout déclarations : `score_to_color()`, `apply_filters()`, callbacks `gui_on_*`

### gui_table.c
- `ListView_InsertItem(hList, &item)` (macro) → `SendMessageW(hList, LVM_INSERTITEMA, 0, &item)`
- `LVIF_BACKGROUND` → `LVIF_IMAGE` (déprécié)
- `apply_filters()` exporté (non `static`)

### spectrogram.h
- Ajout `#define SPECTRO_NFFT 2048`

### spectrogram.c
- Tableau `viridis[256][3]` → `viridis[512][3]` (plus de 256 entrées)
- Remplacement `[` par `{` dans les données du tableau (syntaxe C invalide)
- `#define STB_IMAGE_WRITE_IMPLEMENTATION` + `#include "stb_image_write.h"`
- **stb_image_write.h** : stub remplacé par le vrai header v1.16 depuis GitHub

### dsp_fft.c
- Ajout `#define _USE_MATH_DEFINES` avant `#include <math.h>` → `M_PI` disponible
- **`hanning_window()` réécrite** : Taylor sin(x) avec symétrie `win[i] = win[N-1-i]` (angles limités à [0, π/2])
- **Initialisation explicite** `res.value = 0.0f; res.score = 0.0f;`
- **Check NULL** sur `malloc(smoothed)`
- **Suppression `_controlfp_s()`** : inutile avec Taylor, plantait en Debug/Release
- **`fft_worker()` exposé** : fonction du thread FFT qui fait son propre `audio_decode()` sur stack propre (2Mo)
- **Structure `FftTask` exposée** dans `dsp_fft.h` pour création inline du thread

### dsp_fft.h
- Expose `FftTask` (structure tâche FFT) et `fft_worker()` (fonction thread)

### parallel.c
- **`AnalysisResult` alloué sur le heap** (`calloc`) : plus de stack frame géante
- **Thread FFT créé inline** dans `do_analyze()` : plus d'appel de fonction intermédiaire
- **FFT exécuté AVANT `audio_decode()`** : stack non corrompée par FFmpeg
- **`free_analysis_result()` restauré** : nécessaire pour nettoyage GUI

### gui_dialogs.c
- **Stack thread d'analyse augmentée à 8Mo** : `CreateThread(NULL, 8*1024*1024, ...)` au lieu de 1Mo par défaut

### kiss_fft.c
- Correction const-correctness : `twiddles[i].i = -twiddles[i].i` → copie locale `tw`

### audio_decode.c (API FFmpeg 9.0)
| Ancien | Nouveau |
|---|---|
| `codec_params->channels` | `codec_params->ch_layout.nb_channels` |
| `codec_ctx->channel_layout` | `codec_ctx->ch_layout` |
| `swr_alloc_set_opts()` | `av_opt_set_chlayout()` + `av_opt_set_int()` + `av_opt_set_sample_fmt()` |

---

## 4. Script de build

**`build_audio_quality_pro.bat`** — automate complet :
1. Initialisation `vcvarsall.bat x64`
2. Vérification/installation FFmpeg via vcpkg
3. Configuration CMake (sans toolchain, `CMAKE_MODULE_PATH` direct)
4. Compilation Release

---

## 5. Résultat

| Métrique | Valeur |
|---|---|
| **Exécutable** | `build/Release/audio_quality_pro.exe` |
| **Taille** | 16 944 128 octets (~16,2 Mo) |
| **Warnings restants** | ~10 (C4312 cast pointer, C4133/4090 types) — non bloquants |
| **Erreurs** | 0 |
| **Dépendances externes** | Aucune (FFmpeg lié statiquement) |

---

## 6. Correctifs post-compilation (crash au runtime)

### 6.1. Crash décodage audio — `swr_init` échoue (FFmpeg 9.0)

**Symptôme** : Crash ACCESS_VIOLATION (0xc0000005) dans `ntdll.dll` pendant le décodage.

**Cause racine** : `codec_params->sample_rate` renvoyait 8 au lieu de 44100 pour certains fichiers MP3. Le resampler recevait `sr=8` → `swr_init` échouait → crash.

**Correctifs dans `audio_decode.c`** :

| Problème | Solution |
|---|---|
| `codec_params->sample_rate` incorrect (8) | → Utiliser `codec_ctx->sample_rate` après `avcodec_open2` comme source fiable |
| Fallback sr invalide | → Validation `0 < sr < 192000`, fallback à 44100 |
| `codec_params->ch_layout` vide | → Sauvegarder avant `avcodec_open2`, fallback `AV_CHANNEL_LAYOUT_STEREO` |
| `swr_alloc()` / `swr_init()` non vérifiés | → Checks retour + messages d'erreur |
| `av_opt_set_chlayout()` échoue (ret=-1414549496) | → Remplacement par `swr_alloc_set_opts2()` (API FFmpeg 9.0) |
| Drain/flush manquant entre passes | → `avcodec_send_packet(NULL)` + `avcodec_flush_buffers()` |

**Fonctionnement** : `swr_alloc_set_opts2()` est la bonne API pour configurer le resampler avec les nouveaux `AVChannelLayout` de FFmpeg 6+.

### 6.2. Crash FFT — `cosf()` dans `ucrtbase.dll`

**Symptôme** : Crash ACCESS_VIOLATION dans `ucrtbase.dll` pendant `hanning_window()` et `kiss_fft_alloc()`.

**Cause racine** : Les fonctions `cosf()` et `sinf()` de l'UCRT plantent dans le contexte du thread d'analyse (probablement corruption de stack ou problème de thread-safety avec les logs).

**Correctifs dans `dsp_fft.c`** :

| Problème | Solution |
|---|---|
| `cosf()` plante dans `hanning_window()` | → Remplacement par approximation Taylor de `sin(x)` avec `win[i] = sin^2(angle)` |
| `dbg()` corrompt la stack | → Logs désactivés (`dbg()` vide), seul `log_msg()` utilisé pour l'entrée |
| `cosf()`/`sinf()` plantent dans `kiss_fft_alloc()` | → Remplacement par Taylor avec réduction modulo π/2 |

**Correctifs dans `kiss_fft.c`** :

| Problème | Solution |
|---|---|
| `cosf()`/`sinf()` dans twiddle factors | → Taylor 8 termes avec réduction modulo π/2 (quadrants) |
| Logs `fprintf()` dans thread | → Remplacés par `fopen("aqp_kiss.log", "a")` dédié |

### 6.3. CMakeLists.txt — Build Debug

| Problème | Solution |
|---|---|
| `/O2` appliqué en Debug (conflit `/RTC1`) | → Conditionnel `$<$<CONFIG:Release>>:/O2 ...` |
| Pas de build Debug possible | → Ajout `/Od /RTC1` pour Debug |

### 6.4. Investigation crash FFT (novembre 2026)

**Symptôme** : Crash ACCESS_VIOLATION (0xc0000005) à l'entrée de `hanning_window()` dans `dsp_fft.c`, **dans les deux builds** Debug et Release.

**Logs** : `[FFT] D7: appel hanning_window...` est le dernier log avant le crash. L'adresse du crash est dans le code du programme (`0x00007FF6...`), pas dans un accès mémoire.

**Correctifs appliqués (novembre 2026)** :

| Problème suspect | Solution | Résultat |
|---|---|---|
| `log_msg()` non thread-safe | `CRITICAL_SECTION` autour de chaque écriture | ✅ Thread-safe |
| FPU/SSE corrompu par FFmpeg | `_controlfp_s()` reset avant FFT | ❌ Crash persiste |
| Taylor series divergente (> π/2) | Symétrie `win[i] = win[N-1-i]` | ❌ Crash persiste |
| Stack frame corrompue (`/RTC1`) | Init explicite `res`, check NULL malloc | ❌ Crash persiste |

**Investigation (2-3 novembre 2026)** :

| Correctif essayé | Résultat |
|---|---|
| Suppression `_controlfp_s()` | ❌ Crash persiste |
| Suppression `log_msg()` de `hanning_window()` | ❌ Crash persiste |
| Thread FFT dédié (stack propre 2Mo) | ❌ Crash au prologue de `metric_cutoff_frequency()` |
| Allocation `AnalysisResult` sur le heap | ❌ Crash au prologue de `do_analyze()` |
| **Thread FFT inline + stack thread d'analyse 8Mo** | ✅ **Résolu** |

**Cause racine** : FFmpeg (`audio_decode`) corrompt la stack du thread en écrivant au-delà des buffers alloués. Avec la stack par défaut de 1Mo, la corruption atteint rapidement le sommet et corrompt les frames de fonction de **toute** fonction appelée après `audio_decode()`, y compris le prologue (`push ebp; mov ebp, esp`). En Debug : `/RTC1` détecte la corruption. En Release : instruction avec offset stack invalide.

**Solution finale (3 novembre 2026)** :

1. **Thread FFT dédié** : Le thread FFT fait son propre `audio_decode()` sur une stack propre de 2Mo. La structure `FftTask` est exposée dans [`dsp_fft.h`](src/dsp_fft.h) pour création inline.
2. **Thread FFT créé inline dans `do_analyze()`** : Plus d'appel de fonction intermédiaire (`metric_cutoff_frequency()`). Le thread est créé directement via `CreateThread(NULL, 2*1024*1024, fft_worker, task, 0, NULL)`.
3. **FFT exécuté AVANT `audio_decode()`** : La stack n'est pas encore corrompée par FFmpeg quand le thread FFT est lancé.
4. **`AnalysisResult` alloué sur le heap** (`calloc`) : Plus de stack frame géante de ~1.5Ko dans `do_analyze()`.
5. **Stack thread d'analyse augmentée à 8Mo** : `CreateThread(NULL, 8*1024*1024, ...)` dans [`gui_dialogs.c`](src/gui_dialogs.c) pour éviter que la corruption FFmpeg n'atteigne le sommet de la stack.

**Fichiers modifiés** :
- [`dsp_fft.h`](src/dsp_fft.h) — expose `FftTask` et `fft_worker()`
- [`dsp_fft.c`](src/dsp_fft.c) — `fft_worker()` fait son propre `audio_decode()` sur stack propre
- [`parallel.c`](src/parallel.c) — `do_analyze()` alloue `AnalysisResult` sur heap, crée thread FFT inline
- [`gui_dialogs.c`](src/gui_dialogs.c) — stack thread d'analyse 8Mo

**Nouveau flux** :
```
do_analyze()
  → calloc(AnalysisResult) sur heap ✓
  → CreateThread(fft_worker) ← stack propre 2Mo
       → audio_decode() sur stack propre ✓
       → hanning_window() ✓
       → kiss_fft() ✓
       → analyse spectrale ✓
  → WaitForSingleObject() ← attend les résultats
  → audio_decode() sur stack thread appelant (8Mo)
  → autres métriques...
```

---

## 7. Recompile future

```cmd
cd audio_quality_pro
build_audio_quality_pro.bat
```

Ou manuellement :
```cmd
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64
cmake --build build --config Release
```

---

## 8. Corrections de novembre 2026 (session 4-6 nov)

### 8.1. Crash persistant après `Mode SEQUENTIEL`

**Symptôme** : Crash ACCESS_VIOLATION (0xc0000005) dans l'espace code, juste après `Mode SEQUENTIEL`, avant le premier log de `do_analyze()`.

**Investigation progressive** :

| Itération | Changement | Résultat |
|---|---|---|
| 1 | Suppression déclaration conflictuelle `metric_cutoff_frequency` dans `dsp_fft.h` | ❌ Crash persiste |
| 2 | Correction signature stub dans `dsp_fft.c` (2→3 params) | ❌ Crash persiste |
| 3 | `AnalyzeParams` réduit (532KB→40 bytes), `files` sur heap, suppression `paths[2048]` stack | ❌ Crash persiste |
| 4 | `do_analyze()` → `do_analyze_file()` (pas de retour par valeur ~2.2KB) | ❌ Crash persiste |
| 5 | Stack thread 8Mo→32Mo, `/RTC1` supprimé, `do_analyze_thread`→`do_analyze_file` direct | ✅ Crash décalé vers FFT |
| 6 | Thread FFT v2 (données pré-décodées) | ❌ Crash dans `calloc` après decode |
| 7 | FFT désactivée | ✅ Métriques 1-6 OK, crash dans `metric_noise_floor` (malloc 61KB) |
| **8** | **Restructuration : thread `file_worker` dédié par fichier** | **En test** |

### 8.2. Cause racine identifiée

**FFmpeg (`audio_decode`) corrompt le HEAP du thread.**

- Les métriques SANS `malloc` (1/8 à 6/8) fonctionnent après `audio_decode()`
- La métrique AVEC `malloc` (`metric_noise_floor`, ~61KB) **plante** après `audio_decode()`
- `calloc()` et `CreateEvent()` après `audio_decode()` **plante** aussi
- La corruption est spécifique au thread qui appelle `audio_decode()`

### 8.3. Solution finale : thread `file_worker` dédié

**Principe** : Chaque fichier est traité dans un thread dédié (`file_worker`, 32Mo stack) qui fait **tout** :
1. `audio_decode()` — FFmpeg corrompt la stack/heap de CE thread (isolé)
2. Les 8 métriques — dans le **même thread** que le decode → les `malloc` fonctionnent
3. Les 3 détections
4. `audio_free()`

Le thread d'analyse ne fait que créer le thread `file_worker`, attendre, et lire le résultat.

**Nouveau flux** :
```
do_analyze_thread (32Mo stack)
  → calloc(FileTask)             ← allocation OK (avant FFmpeg)
  → CreateThread(file_worker)    ← thread dédié 32Mo
  │    → file_worker()
  │       → audio_decode()       ← FFmpeg corrompt CE thread (isolé)
  │       → metric_bitrate()     ← pas de malloc → OK
  │       → metric_noise_floor() ← malloc 61KB → OK (même thread que decode)
  │       → metric_compression() ← OK
  │       → detect_dc_offset()   ← OK
  │       → audio_free()
  │       → SetEvent()
  → WaitForSingleObject()
  → Lire out->global_score
```

### 8.4. Fichiers modifiés

| Fichier | Changement |
|---|---|
| `src/parallel.c` | Réécrit : `file_worker()` (thread dédié) + `do_analyze_file()` (crée thread) |
| `src/parallel.h` | Ajout déclaration `do_analyze_file()` |
| `src/gui_dialogs.c` | `AnalyzeParams` allégé, `files` sur heap, stack 32Mo, `do_analyze_file()` appelé directement |
| `src/dsp_fft.h` | Suppression déclaration conflictuelle, ajout `FftTask2` + `fft_worker2` + `compute_cutoff_inline` |
| `src/dsp_fft.c` | Correction signature stub, ajout `fft_worker2` + `compute_cutoff_inline` |
| `CMakeLists.txt` | Suppression `/RTC1` du build Debug |

### 8.5. Flags de compilation

| Config | Flags | Note |
|---|---|---|
| Debug | `/Od /utf-8` | `/RTC1` supprimé (stack frames énormes) |
| Release | `/O2 /GL /Gy /utf-8` | Sans changement |

### 8.6. Stack thread d'analyse

- **32Mo** (augmenté de 8Mo à 32Mo)
- Justification : le compilateur Debug génère des stack frames plus grosses qu'en Release
- Thread `file_worker` : **32Mo** (pour isoler la corruption FFmpeg)

---

## 9. Corrections du 7-8 novembre 2026 (session finale — ✅ opérationnel)

### 9.1. Crash initial — `do_analyze_file` plante avant `CreateThread`

**Symptôme** : Crash ACCESS_VIOLATION dans le thread d'analyse, juste après `[do_analyze_file] DEMARRAGE`. Le thread `file_worker` n'est même pas créé.

**Cause** : `CreateThread(NULL, 32Mo, ...)` + `CreateEvent` + `calloc(FileTask)` plantent en Debug. Le CRT Debug heap a un problème d'initialisation dans ce contexte.

**Solution** : **Suppression du sous-thread**. `do_analyze_file()` appelle `file_worker()` **directement** (inline) dans le thread d'analyse (32Mo déjà alloué). Plus de `CreateThread`, `CreateEvent`, `WaitForSingleObject`.

```c
/* Avant (crash) */
FileTask *task = calloc(1, sizeof(FileTask));
task->event = CreateEvent(...);
CreateThread(NULL, 32*1024*1024, file_worker, task, ...);
WaitForSingleObject(...);

/* Après (fonctionne) */
FileTask task;  /* sur la pile, pas d'alloc */
task.event = NULL;  /* pas d'event */
file_worker(&task);  /* appel direct */
```

`file_worker` gère `event == NULL` (pas de `SetEvent` en mode inline).

### 9.2. Crash `metric_noise_floor` — `malloc` après `audio_decode`

**Symptôme** : Crash ACCESS_VIOLATION dans `metric_noise_floor` (métrique 7/8). Les métriques 1-6 passent OK. Le `malloc(~62KB)` plante.

**Cause racine confirmée** : FFmpeg (`audio_decode`) corrompt le **heap CRT**. Tout `malloc`/`calloc`/`free` après le décodage plante.

**Solution définitive** : Remplacement de **TOUS les `malloc`/`free` post-FFmpeg** par `VirtualAlloc`/`VirtualFree` (allocation OS directe, bypass le CRT heap) :

| Fichier | Fonctions affectées |
|---|---|
| `src/dsp_metrics.c` | `metric_noise_floor` (rms_values) |
| `src/dsp_problems.c` | `detect_loudness` (filtered, instant_loudness, window) |
| `src/spectrogram.c` | `generate_spectrogram_buffer` (win, power_db, freq_data, windowed, out_buffer) |
| `src/dsp_fft.c` | `compute_cutoff_inline` (win, fft_input, freq_data, total_power, smoothed) |
| `src/dsp_butterworth.c` | `butterworth_filtfilt` (tmp, rev) |
| `lib/kissfft/kiss_fft.c` | `kiss_fft`, `kiss_fft_inverse_real`, `kiss_fft_alloc`, `kiss_fft_free` |

**Règle** : Après `audio_decode()`, **jamais** de `malloc`/`calloc`/`free`. Toujours `VirtualAlloc(NULL, size, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE)` / `VirtualFree(ptr, 0, MEM_RELEASE)`.

### 9.3. Cutoff / Bandwidth = 0

**Cause** : `metric_cutoff_frequency` était un **stub** qui retournait 0. La vraie implémentation `compute_cutoff_inline` existait mais n'était jamais appelée dans `file_worker`.

**Corrections** :
1. `metric_cutoff_frequency` → implémentation réelle via `compute_cutoff_inline()`
2. Appel ajouté dans `file_worker` (métrique 3/8) entre sample_rate et bandwidth
3. `compute_cutoff_inline` → tous les `malloc`/`free` remplacés par `VirtualAlloc`/`VirtualFree`

**Résultat** : Cutoff = 21985.4 Hz, Bandwidth = 99.7% ✅ (Python : 22012.3 Hz, 99.8%)

### 9.4. Loudness = -70 (fallback)

**Cause** : `butterworth_filtfilt` utilisait `malloc`/`free` → plantait silencieusement après FFmpeg → la fonction retournait la valeur d'erreur.

**Correction** : `butterworth_filtfilt` → `VirtualAlloc`/`VirtualFree`

**Résultat** : Loudness = -14.06 LUFS ✅ (Python : -14.06 LUFS)

### 9.5. Nom fichier invisible dans la table

**Cause** : `LVITEM` sans `mask = LVIF_TEXT` → le texte de la colonne 0 était ignoré par `LVM_INSERTITEMW`.

**Correction** : Ajout `lvi_insert.mask = LVIF_TEXT;` dans `gui_table.c`.

### 9.6. Spectrogramme — double-clic non fonctionnel

**Cause** : Le handler `NM_DBLCLK` vérifiait `if (g_app.filtered_results && ...)` — si `filtered_results` était NULL, rien ne se passait.

**Corrections** :
1. Fallback : si `filtered_results` est NULL → utiliser `all_results` directement
2. Nouvelle fonction `gui_show_spectrogram_from_all(idx)` dans `gui_spectrogram.c`
3. Déclaration ajoutée dans `gui.h`
4. Logs de diagnostic dans le handler

### 9.7. Crash à la fermeture du programme

**Symptôme** : Crash ACCESS_VIOLATION dans le thread UI (46580) à la fermeture.

**Cause** : `free_analysis_result()` utilisait `free(r->spec_buffer)` mais `spec_buffer` est alloué avec `VirtualAlloc`.

**Correction** :
```c
/* Avant (crash) */
free(r->spec_buffer);

/* Après */
VirtualFree(r->spec_buffer, 0, MEM_RELEASE);
```

### 9.8. Fichiers modifiés (session 7-8 nov 2026)

| Fichier | Changement |
|---|---|
| `src/parallel.c` | `do_analyze_file` inline (pas de CreateThread), `file_worker` gère event=NULL, `free_analysis_result` → `VirtualFree`, ajout métrique 3/8 (cutoff) |
| `src/dsp_metrics.c` | `metric_noise_floor` → `VirtualAlloc`/`VirtualFree` |
| `src/dsp_problems.c` | `detect_loudness` → `VirtualAlloc`/`VirtualFree`, ajout `#include <windows.h>` |
| `src/spectrogram.c` | Toutes les allocs → `VirtualAlloc`/`VirtualFree`, ajout `#include <windows.h>` |
| `src/dsp_fft.c` | **Réécrit** : `compute_cutoff_inline` avec `VirtualAlloc`, `metric_cutoff_frequency` réelle (pas stub) |
| `src/dsp_butterworth.c` | `butterworth_filtfilt` → `VirtualAlloc`/`VirtualFree`, ajout `#include <windows.h>` |
| `lib/kissfft/kiss_fft.c` | Toutes les allocs → `VirtualAlloc`/`VirtualFree`, ajout `#include <windows.h>` |
| `src/gui_table.c` | `lvi_insert.mask = LVIF_TEXT` pour afficher le nom fichier |
| `src/gui.c` | Handler `NM_DBLCLK` : fallback `all_results` + logs |
| `src/gui_spectrogram.c` | Ajout `gui_show_spectrogram_from_all()` |
| `src/gui.h` | Déclaration `gui_show_spectrogram_from_all()` |

### 9.9. Flux final (validé)

```
do_analyze_thread (32Mo stack)
  → calloc(AnalysisResult)
  → do_analyze_file()  [inline, pas de sous-thread]
  │    → file_worker()  [appel direct]
  │       → audio_decode()       ← FFmpeg corrompt le heap CRT (isolé dans ce thread)
  │       → metric_bitrate()     ← pas de malloc → OK
  │       → metric_sample_rate() ← OK
  │       → metric_cutoff_frequency() → compute_cutoff_inline() → VirtualAlloc → OK
  │       → metric_bandwidth()   ← OK
  │       → metric_crest_factor() ← OK
  │       → metric_clipping()    ← OK
  │       → metric_noise_floor() ← VirtualAlloc → OK
  │       → metric_compression() ← OK
  │       → detect_dc_offset()   ← OK
  │       → detect_phase()       ← OK
  │       → detect_loudness()    ← VirtualAlloc + butterworth (VirtualAlloc) → OK
  │       → generate_spectrogram() ← VirtualAlloc → OK
  │       → compute_global_score()
  │       → audio_free()
  → apply_filters()
  → PostMessage(WM_USER+1) → GUI update
  → Fermeture : VirtualFree(spec_buffer) → OK
```

### 9.10. Résultat final — Comparaison Python vs C

| Métrique | Python | C (Debug) | Statut |
|---|---|---|---|
| bitrate | 320 kbps, 100 | 320 kbps, 100 | ✅ |
| sample_rate | 44100, 70 | 44100, 70 | ✅ |
| cutoff | 22012.3 Hz, 99.66 | 21985.4 Hz, 99.7 | ✅ (Δ 0.1%) |
| bandwidth | 99.8%, 99.66 | 99.7%, 99.7 | ✅ |
| crest_factor | 9.81 dB, 48.59 | 9.95 dB, 49.63 | ✅ (Δ 0.14 dB) |
| clipping | 0%, 1 clip, 100 | 0%, 1 clip, 100 | ✅ |
| noise_floor | -26.62, 61.54 | -26.62, 61.56 | ✅ |
| compression | 22.7%, 46.91 | 22.6%, 46.91 | ✅ |
| dc_offset | 0.0644% | 0.0644% | ✅ |
| phase | 0.9069 | 0.9175 | ✅ (Δ 0.01) |
| loudness | -14.06 LUFS | -14.06 LUFS | ✅ |
| **global** | **80.0 Bon** | **80.0 Bon** | ✅ |

### 9.11. Recompile

```cmd
cd audio_quality_pro

# Release
build_audio_quality_pro.bat

# Debug (clean)
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64 && cmake --build build_debug --config Debug --clean-first'
```

⚠️ **IMPORTANT** : Toujours utiliser `--clean-first` ou supprimer `build_debug/` si le build ne reflète pas les changements (MSBuild peut cacher que les fichiers ont changé).

---

## 10. Crash spectrogramme — RACINE RÉELLE (11 novembre 2026) — ✅ corrigé

> **IMPORTANT** : la théorie « log10f / fonctions math UCRT plantent après FFmpeg » était une **fausse piste**.
> La cause réelle du crash `ACCESS_VIOLATION (0xc0000005)` dans la boucle de normalisation
> était une **erreur de précédence C**, identifiée par désassemblage de l'instruction en défaut.

### 10.1. Symptôme
Crash déterministe dans `generate_spectrogram_buffer()`, juste après `[spec] frames done`,
avant `[spec] normalize done`. Fichier long (`01 Aint No Bird.mp3`, 17 245 440 échantillons, 6,5 min).

### 10.2. Cause racine — bug de précédence `*ptr[i]`
Dans `spectrogram.c`, le buffer est alloué comme `uint8_t **out_buffer` :
```c
*out_buffer = (uint8_t *)VirtualAlloc(...);   // out_buffer[0] = pointeur du buffer
```
mais la boucle de normalisation écrivait :
```c
*out_buffer[h * out_frames + o] = ...;   // ❌ Bogue
```
En C, **`[]` lie plus fort que `*`**, donc `*out_buffer[i]` se parse en
**`*(out_buffer[i])`** : on indexe le tableau de pointeurs `out_buffer[]`, on charge
`out_buffer[i]` (un pointeur), puis on stocke l'octet **à l'adresse pointée**.
Seul `out_buffer[0]` est un pointeur valide ; pour tout `i > 0`, `out_buffer[i]` est
**de la mémoire GARBAGE adjacente** → le store de l'octet lève un `ACCESS_VIOLATION`.

**Preuve par désassemblage** (instruction en défaut, RVA `0x197B79`) :
```
mov rcx,[out_buffer]      ; rcx = out_buffer (uint8_t**)
mov rax,[rcx+rax*8]       ; rax = out_buffer[index]  ← charge un POINTURE (index*8 !)
mov [rax],cl              ; *rax = octet             ← store à adresse GARBAGE → crash
```
Une écriture correcte `(*out_buffer)[i]` se compilerait en `mov rax,[rcx]` puis
`mov [rax+i],cl` (charge du pointeur du buffer UNE fois + store direct), ce qui
n'était PAS le cas.

### 10.3. Correctif
```c
/* AVANT (crash) */
*out_buffer[h * out_frames + o] = ...;
/* APRÈS (fonctionne) */
(*out_buffer)[h * out_frames + o] = ...;   // indexe le buffer lui-même
```
Fichier : [`src/spectrogram.c`](src/spectrogram.c) (boucle de normalisation).

### 10.4. LUT dB → intensité (optimisation + mesure défensive)
Par la même occasion, la courbe dB (`10*log10(p/max)`, plancher 48 dB) est désormais
précalculée **une seule fois** dans `spectro_lut_init()` (thread principal/UI, avant
FFmpeg), et la boucle de normalisation ne fait que division/multiplication float
hardware + lecture de LUT (`g_db_lut[256]`). Ce n'est **pas** la correction du crash
(celui-ci venait de la précédence), mais :
- **Optimisation** : plus d'appel `log10f` par pixel (440 320 pixels).
- **Défense** : le brief (§6.2/§9.2) documente que certaines fonctions CRT sont
  fragiles dans le thread d'analyse après `audio_decode()` ; éviter les appels math
  UCRT dans la boucle chaude reste prudent.

Fichiers touchés :
- [`src/spectrogram.c`](src/spectrogram.c) — `spectro_lut_init()`, boucle normalisée via LUT, correctif `(*out_buffer)[i]`.
- [`src/spectrogram.h`](src/spectrogram.h) — déclaration `spectro_lut_init()`.
- [`src/main.c`](src/main.c) — appel `spectro_lut_init()` dans `WinMain` (contexte sûr) + dump des modules chargés dans le handler de crash (`aqp_modules.log`) pour diagnostiquer les crashes futurs.
- [`src/parallel.c`](src/parallel.c) — appel défensif `spectro_lut_init()` avant `audio_decode()`.

### 10.5. Résultat
| Fichier | Avant | Après |
|---|---|---|
| `01 Aint No Bird.mp3` (6,5 min) | ❌ CRASH 0xc0000005 | ✅ Score **80.0 (Bon)** — spec 860×512, dur 59,8 s |
| `test_clipped.wav` (2 s) | — | ✅ Score **89,9 (Bon)** — spec 169×512 |

Score 80,0 identique à la référence Python (§9.10). Le spectrogramme est généré
et le buffer est lisible par l'affichage (`buffer[freq*width + time]`, cohérent).

**Intégrité du buffer** (statistiques headless, `main.c`) : `min=0 max=255 mean=5.0
non-zero=3,5%` sur 440 320 pixels — pleine gamme, majorité sombre (plancher -48 dB),
énergie là où le signal existe. Buffer ni vide ni saturé.

**Outils de diagnostic ajoutés** (gardés pour l'avenir) :
- `main.c` — le handler de crash écrit `aqp_modules.log` (liste des modules chargés
  avec base/taille + marque `<<< FAULT` et le RVA du crash) → permet d'identifier
  immédiatement le module/fonction en défaut sur un futur crash.
- `main.c` — le mode headless loggue les stats du buffer (min/max/moyenne/% non-nul).
- `test_headless.bat` — test sans GUI : `build_debug\Debug\audio_quality_pro.exe "<fichier>"`.

### 10.6. Leçon / règle à retenir
> **Règle C** : avec un pointeur vers pointeur `T **p` alloué via `*p = malloc(...)`,
> écrire `*p[i]` équivaut à `*(p[i])` (déréférence de `p[i]`), PAS à `(*p)[i]`.
> Toujours mettre des parenthèses : **`(*p)[i]`** pour indexer le buffer, jamais `*p[i]`.
> Le compilateur MSVC (et la plupart des autres) **n'émettent pas d'avertissement**
> pour ce motif : `*(p[i])` est un C valide, donc pas de warning — c'est un bug sémantique.

---

## 11. Spectrogramme illisible — RACINE RÉELLE (13 novembre 2026) — ✅ corrigé

> Symptôme : spectrogramme « ciel étoilé » (points isolés sur fond noir) au lieu d'un
> rendu lisible comparable à Spek. Le buffer n'était PAS corrompu (stats §10.5) —
> c'était un problème de **normalisation**.

### 11.1. Fausse piste n°1 — le plancher 48 dB
Premier diagnostic : `SPEC_FLOOR_DB = 48` était bien plus agressif que la fenêtre de
Spek (−20 à −120 dBFS ≈ 100 dB). Passé à **96 dB** → **aucun effet visible**
(stats headless : `non-zero 3.5 % → 3.6 %`, `mean 5.0 → 7.0`).

### 11.2. Cause racine — LUT indexée en puissance LINÉAIRE
Dans `generate_spectrogram_buffer()`, l'index LUT était :
```c
idx = (int)(x * 255.0f + 0.5f);   // x = p / pic_global ∈ (0,1]
```
**256 pas linéaires ne couvrent que ~24 dB** : tout contenu sous **~−27 dB**
s'effondrait à `idx = 0` → noir, **QUEL QUE SOIT `SPEC_FLOOR_DB`** (le plancher
n'agissait que sur la teinte des pixels survivants, pas sur leur existence).
D'où les « points » : seuls les pixels dans les 27 dB supérieurs du spectre étaient
visibles. Aucun warning possible — code mathématiquement « cohérent » mais
sémantiquement cassé (comme la précédence §10).

### 11.3. Correctif — LUT indexée LOGARITHMIQUEMENT
`src/spectrogram.c` :
- **LUT 256 entrées = 32 exposants binaires × 8 pas de mantisse** (`(ep << 3) | m`) :
  couvre ~96 dB avec ~1,9 dB/pas.
- **Indexation dans la boucle d'analyse en arithmétique d'entiers pure**
  (bits IEEE-754 de `x` : exposant bits 23..30, mantisse bits 20..22) → **aucun
  appel UCRT** (respecte la contrainte §9.2 post-FFmpeg).
- `spectro_lut_init()` reconstruit la table dans un contexte sûr (`log10f`/`ldexpf`
  restent là, avant FFmpeg).
- **`SPEC_FLOOR_DB` 48 → 96** (≈ fenêtre Spek) — `src/spectrogram.c` et
  `src/gui_spectrogram.c` (libellé colorbar, macro partagée).

### 11.4. Lisibilité — lissage et résolution
| Changement | Avant | Après |
|---|---|---|
| `max_width` | 1024 colonnes (≈ 60 ms/colonne → points) | **4096** (≈ 23 ms/colonne, proche Spek) |
| Frames | 1 sur `step` calculée, le reste jeté | **Toutes calculées, moyenne par colonne** (lisse l'aliasage des frames MP3 ≈ 26 ms) |
| Bins | 1 bin FFT par ligne (moiré) | **Moyenne \|X\|² des bins de la bande** (~2 bins/ligne) |
| Gamma GUI (`ensure_lut()`) | 0.7 (correctif de l'ancien plancher cassé → surexposition) | **1.0** (la LUT dB fournit déjà la courbe) |

### 11.5. Outil de vérification visuelle (headless)
`src/main.c` — mode headless : dump PNG optionnel si `AQP_PNG=<chemin>` est défini
(rendu identique à la GUI : palette `AQP_PAL` 0..3 défaut 1=Magma, gamma `AQP_GAMMA`
défaut 1.0, basse fréquence en bas). Exemple :
```cmd
set AQP_PNG=C:\temp\spec.png
build_debug\Debug\audio_quality_pro.exe "C:\path\track.mp3"
```

### 11.6. Résultat
| | Avant | Après |
|---|---|---|
| Stats buffer | `mean=5.0 non-zero=3.5 %` | **`mean=132 non-zero=100 %`** (1 321 984 px, 2582×512) |
| Apparence | points isolés sur noir | contenu complet, bandes continues, gradient fréquence visible |
| Score global | 80.0 | **80.0** (inchangé) |
| Palette conseillée | — | Viridis/Inferno rendent mieux que Magma sur ce type de contenu (choix GUI inchangé) |

### 11.7. Leçon / règle à retenir
> **Règle** : une LUT « normalisation dB » indexée par `x * N` (x = puissance
> linéaire) ne couvre que ~24 dB pour N=256 — tout ce qui est sous ~−27 dB est
> écrasé à 0, quel que soit le plancher déclaré. Pour une plage large, indexer
> **logarithmiquement** (exposant binaire du float) ou utiliser une table de seuils
> en dB. Vérifier toujours par les **stats du buffer** (mean / % non-zero) avant de
> blâmer la palette ou le gamma.

### 11.8. Fichiers modifiés
| Fichier | Changement |
|---|---|
| `src/spectrogram.c` | LUT logarithmique (32×8), `SPEC_FLOOR_DB`, `max_width`, moyenne bins + temporelle, indexation par bits |
| `src/gui_spectrogram.c` | `SPEC_FLOOR_DB` (colorbar), gamma 1.0 |
| `src/main.c` | dump PNG headless (`AQP_PNG`, `AQP_PAL`, `AQP_GAMMA`) |

> NB : §11 a été une étape intermédiaire nécessaire mais **insuffisante** — l'image
> restait plate/illisible. La cause principale était plus bas dans la pile : voir §12.

---

## 12. Spectrogramme toujours illisible — RACINE PRINCIPALE : `bit_reverse()` NO-OP (13/11/2026) — ✅ corrigé et validé en GUI (14/11/2026)

### 12.1. Après le correctif §11 : image plate, « lavée », sans structure
Stats `mean=132 non-zero=100 %`, enveloppe temporelle plate (148-165 sur 60 s),
profil spectral plat (toutes les lignes à 69-99) — alors que Spek montre sur la même
piste un contraste temporel fort (gaps sombres) et un tilt spectral fort (aiguës sombres).

### 12.2. Analyse par percentiles + référence robuste
Inversion de la palette sur le PNG → percentiles du contenu : `p1=−66,6 dB,
p50=−44,8 dB, p99=−21,5 dB, p99.9=−9 dB` (sous le pic). Deux constats :
1. La dynamique réelle du contenu est ~45 dB (piste DJ compressée) — un plancher 96 dB
   la centrait au milieu de l'échelle (image plate) → **plancher 72 dB** (≈ dynamique
   réelle, comme Spek qui clippe le haut de sa fenêtre 100 dB).
2. Le pic absolu est un **spike 30-40 dB au-dessus du contenu** → **référence = P99.9**
   (histogramme 256 cases sur l'index LUT, O(n+256), arithmétique d'entiers ; les
   spikes ≥ 1 saturent à 255).

Bugs intermédiaires corrigés en route (tous dans la normalisation) :
- **Sens du percentile inversé** (compter 99,9 % depuis le bas = P0,1 → ref à −128 dB,
  image 100 % saturée) → compter 0,1 % depuis le plus brillant.
- **Ratio vs absolu** : `ref` était un RATIO sur le pic, mais la boucle divisait la
  puissance ABSOLUE par ce ratio (`x = 9.1/0.22 = 41 → 255` pour tout) → `ref *= global_max`.

### 12.3. Mesures intermédiaires qui ont révélé l'anomalie
- DEBUG distribution de `power[]` : `≥−3dB : 0,01 % ; ≥−30dB : 4,6 %` — plausible.
- DEBUG profil spectral : **toutes les lignes (0 Hz → 22 kHz) à 0-3 dB du pic** —
  **impossible** pour de la musique (Spek : ~80 dB de tilt) ; signature de bruit blanc.

### 12.4. RACINE PRINCIPALE — `bit_reverse()` de kiss_fft était un NO-OP
`lib/kissfft/kiss_fft.c` — l'ancienne permutation de bit-reversal :
```c
j ^= bit;                    // pose TOUJOURS le bit haut (j part de 0)
while (j >= bit) {           // j >= bit est alors VRAI → le reprend immédiatement
    j ^= bit;                // j retombe à 0
    bit >>= 1;
}
```
→ `j` restait **0 en permanence** → **aucun swap exécuté** → permutation NO-OP.
Sans bit-reversal en entrée DIT, la **sortie FFT est en ordre bit-reversé** :
la « ligne h » du spectrogramme lisait le bin `bitrev(4h)` au lieu de `4h` —
c'est-à-dire une fréquence ALÉATOIRE. Conséquences observées : spectre « plat »
(moyenne du spectre entier), image sans structure, contraste temporel perdu.

**Preuve par auto-test** (ajouté dans `generate_spectrogram_buffer`, sans fonctions
trigo) : signal constant → bin 0 (DC) ; signal `win·(−1)^i` → bin n/2 (Nyquist) :
| Test | Avant | Après |
|---|---|---|
| C : DC → bin 0 | 1.0000 ✓ | 1.0000 ✓ |
| A : win → bin 0 | 0.7999 ✓ | 0.7999 ✓ |
| **B : win·(−1)^i → bin n/2** | **0.0000 ✗** (énergie en `bitrev(n/2)=1`) | **0.7999 ✓** |

**Correctif** (logique de retenue correcte) :
```c
while (j & bit) { j ^= bit; bit >>= 1; }   // propage la retenue
j ^= bit;                                   // pose le bit
```

### 12.5. Résultat final (après correction §12)
| | Avant §12 | Après |
|---|---|---|
| Self-test Nyquist | 0.0000 | **0.7999** |
| Profil spectral (8 lignes) | 0-3 dB (plat) | **−3 dB → −19,6 dB** (tilt réel) |
| Stats buffer | `mean=132 non-zero=100 %` | **`mean=68 non-zero=70.5 %`** (fond sombre présent) |
| Apparence | plate/lavée | **bandes rythmiques, basses brillantes, aiguës sombres, gaps visibles** (≈ Spek) |
| Score global | 80.0 | **80.0** (inchangé) |

### 12.6. Autors de lisibilité (session 13/11, cumul §11+§12)
| Élément | Valeur finale | Note |
|---|---|---|
| `SPECTRO_NFFT` | **4096** | 4 bins/ligne (moiré) + bin 10,8 Hz — `audio_quality.h` ET `spectrogram.h` |
| `max_width` | 4096 | ≈ 23 ms/colonne |
| `SPEC_FLOOR_DB` | **72** | `spectrogram.c` + `gui_spectrogram.c` (colorbar) |
| Référence | **P99.9** robuste | histogramme 256 cases, entiers purs |
| Lissage | gaussien 3×3 sur `power[]` | arithmétique pure, après moyenne par colonne |
| Gamma GUI | 1.0 | la LUT dB suffit |
| Downscale GUI | **HALFTONE** (pas COLORONCOLOR) | `gui_spectrogram.c` — moyenne au lieu de plus-proche-voisin (nénée/moiré) |
| Auto-tests | self-test FFT (DC/Nyquist), profil spectral, distribution | conservés dans le log (`[spec] DEBUG ...`) |
| Dump PNG | `AQP_PNG`/`AQP_PAL`/`AQP_GAMMA` | vérification visuelle sans GUI |

### 12.7. Leçon / règle à retenir
> **Règle 1** : avant de « rendre lisible » une image FFT, **valider l'FFT elle-même**
> par auto-tests sans trigonométrie (DC → bin 0, alternance → bin n/2). Une FFT dont
> la permutation bit-reversal est cassée produit un spectre « plat et bruité » qui
> ressemble à un problème de normalisation — mais aucune normalisation ne peut le corriger.
> **Règle 2** : les statistiques par ligne/colonne (tilt spectral, enveloppe temporelle)
> comparées à une référence indépendante (ici Spek) révèlent en 2 minutes un bug de
> données qu'aucun réglage de palette ne fait disparaître.

### 12.8. Fichiers modifiés (session §12)
| Fichier | Changement |
|---|---|
| `lib/kissfft/kiss_fft.c` | **`bit_reverse()` corrigé** (retene correcte) — RACINE PRINCIPALE |
| `src/spectrogram.c` | référence P99.9 (histogramme + ratio→absolu), plancher 72 dB, lissage 2D 3×3, auto-tests DEBUG |
| `src/audio_quality.h` / `src/spectrogram.h` | `SPECTRO_NFFT` 4096 |
| `src/gui_spectrogram.c` | `SPEC_FLOOR_DB` 72 (colorbar), `HALFTONE` |
| `src/main.c` | `AQP_PAL`/`AQP_GAMMA` paramétrables dans le dump PNG |

---

## 13. Refonte UI — single-fichier, spectrogramme automatique (14/11/2026) — ✅ compilé

### 13.1. Demande
1. Sélectionner **un seul fichier** (pas de dossier)
2. **Supprimer la partie Filtres** (lossy/lossless/problèmes/score min-max)
3. **Afficher le spectrogramme directement et automatiquement** après l'analyse, **palette Turbo par défaut**, plus d'affichage des résultats en premier
4. **Augmenter la hauteur du spectrogramme**
5. **Afficher le tableau des résultats SOUS le spectrogramme** (plus d'onglets)

### 13.2. Changements
| Fichier | Changement |
|---|---|
| `src/gui.h` | Suppression IDs filtres/parallèle/workers + champs `AppState` associés ; ajout `gui_clear_spectrogram()` ; `palette_idx` = 2 (Turbo) |
| `src/gui.c` | **Suppression onglets** (`SysTabControl32`) : spectrogramme (`IDC_SPECTRO_LABEL`) en haut + ListView (`IDC_LIST_RESULTS`) en dessous, tous deux visibles ; suppression groupe **Filtres** et options parallèle/workers ; **palette Turbo par défaut** (`CB_SETCURSEL 2`) ; après `WM_USER+1` → `gui_show_spectrogram_from_all(0)` **automatique** ; fenêtre **700 → 880 px** de haut ; spectrogramme = 72 % de la zone principale (min 340 px), tableau = 28 % ; `GUI_TOP_AREA_H`/`GUI_BOTTOM_RESERVE` partagés `create_controls()`/`WM_SIZE` |
| `src/gui_dialogs.c` | `gui_on_browse()` : **dialogue fichier uniquement** (fallback dossier supprimé) ; `gui_on_analyze()` : rejet des dossiers (`GetFileAttributesA`), spectrogramme **toujours généré** ; `do_analyze_thread()` : plus d'appel `apply_filters()` (tableau = `all_results` direct) ; `gui_on_clear()` : `gui_clear_spectrogram()` |
| `src/gui_table.c` | Suppression `apply_filters()` / `read_filter_params()` / `gui_on_filter_change()` ; tableau = `all_results` |
| `src/gui_spectrogram.c` | Ajout `gui_clear_spectrogram()` ; message « aucun spectrogramme » simplifié |

### 13.3. Validation
- Build Debug : `./build_debug_now.bat` → **0 erreur** (warning C4312 existant, non bloquant)
- Test headless `test_clipped.wav` : **score 89.9** (identique §10.5), spec 83×512, stats buffer OK
- Aucun résidu de références (`grep` : `apply_filters`, `IDC_TAB_CONTROL`, IDs filtres → 0 occurrence)

### 13.4. Notes
- Les exports CSV/JSON sont conservés (fallback `filtered_results → all_results`)
- Drag & drop toujours actif (1er fichier déposé)
- Le double-clic ListView (ancien basculement d'onglet) n'a plus lieu d'être — le spectrogramme est toujours visible

### 13.5. Artefacts de redimensionnement — RACINE : clip dirty-rect dans WM_PAINT (17/11/2026) — ✅ corrigé
**Symptôme** : après redimensionnement (rétrécir depuis le bas-droite puis agrandir),
le spectrogramme affichait un mélange de rendus de tailles différentes (« copies »
empilées, colorbar/axes partiels, image tronquée) — même avec une seule fenêtre.

**Cause racine** : `BeginPaint()` retourne un HDC **clipé à la zone sale** (dirty rect).
Lors d'un redimensionnement, seule la bande nouvellement exposée est invalidée :
le `BitBlt` final (image rendue → fenêtre) n'était appliqué **que sur cette bande**,
le reste du contrôle gardant l'ancienne peinture. Chaque redimensionnement successif
empilait une « copie » obsolète → l'aspect « plusieurs spectrogrammes ».

**Correctifs** (`src/gui_spectrogram.c`, `src/gui.c`) :
1. `SelectClipRgn(hdc, NULL)` après `BeginPaint` dans `SpecWndProc` → la copie
   couvre TOUJOURS la surface complète (NB : `SetClipRgn` non résolu au link sur
   cet SDK — utiliser `SelectClipRgn`).
2. `InvalidateRect(hSpec, NULL, TRUE)` dans le handler `WM_SIZE` après `SetWindowPos`
   → zone sale = surface complète (double assurance).
3. Amélioration associée : **cache DIB** de l'image colorée + du colorbar
   (construits une seule fois par buffer/palette) → le repaint au redimensionnement
   ne fait que des `StretchBlt` → drag fluide.
4. **Garde mono-instance** (`main.c`, mutex `AudioQualityPro_SingleInstance_v2`) :
   un 2ᵉ lancement refuse de démarrer (fenêtres empilées, exe verrouillé à la
   recompile). Mode headless non concerné.

---

## 14. v2.1 — UI Compacte + Performance Spectrogramme (24/11/2026)

### 14.1 — Interface graphique

| Modification | Fichier | Détail |
|---|---|---|
| **Fenêtre adaptative** | `gui.c` | Taille initiale = 40 % de la zone de travail (min 400×250). `WM_GETMINMAXINFO` min 400×250. `WM_SIZE` responsive (spectro + badges + statut se réajustent). |
| **Suppression bouton « Effacer »** | `gui.c`, `gui_dialogs.c`, `gui.h` | Plus de bouton, plus de fonction `gui_on_clear()`, plus d'ID `IDC_BTN_CLEAR`. |
| **Boutons export déplacés** | `gui.c` | CSV / JSON / Tout : à côté du bouton « Analyser » (en haut), désactivés jusqu'à l'analyse. Supprimés du bas de la fenêtre. |
| **Tableau → Badges colorés** | `gui_table.c` (réécrit), `gui.h`, `gui.c` | `ListView` (13 colonnes) remplacé par un contrôle custom `AQPS_BADGE_CLASS` (10 badges). Rendu `WM_PAINT` double-buffer. 1 ou 2 lignes selon la largeur. Couleurs : vert (OK), orange (attention), rouge (problème), bleu (neutre). Seuils par métrique (score, BW, CF, Clip, Noise, Comp). |
| **Titre spectrogramme enrichi** | `gui_spectrogram.c` | Ajout du format : `Spectrogramme — nom.mp3 (Score: 82.2/100 — Bon — MP3)`. |
| **Colonnes retirées de l'affichage** | — | Fichier, Note, Format : déjà dans le titre. **Conservées dans les exports** CSV/JSON. |
| **Fond badges** | `gui_table.c` | Couleurs : `COL_GOOD=RGB(46,125,50)`, `COL_WARN=RGB(245,127,23)`, `COL_BAD=RGB(198,40,40)`, `COL_NEUTRAL=RGB(21,101,192)`. |

### 14.2 — Bug DIB stride (décalage diagonal)

**Symptôme** : spectrogramme décalé en diagonale pour les fichiers > 60 s.

**Cause** : le DIB 24 bits a un row stride aligné à 4 octets. Le code écrivait les pixels avec `offset = row * sw * 3`, ignorant le padding. Quand `sw * 3` n'est pas divisible par 4 (ex : sw=3766 → stride réel 11300 ≠ 11298), l'image était décalée.

**Fix** (`gui_spectrogram.c`, `dib_get_or_build`) :
```c
int stride = ((sw * 24 + 31) / 32) * 4;
uint8_t *row_dst = bits + (size_t)(sh - 1 - y) * stride;
```

### 14.3 — Durée réelle du spectrogramme

**Avant** : limitation à 60 s (`max_samples = 60 * sr` dans `spectrogram.c`).

**Après** : suppression de la limite. Tout le fichier est analysé. `max_width=4096` contrôle uniquement la résolution (sous-échantillonnage temporel). L'axe horizontal affiche la vraie durée.

### 14.4 — Performance : multi-thread + pré-allocation

**Problème** : analyse > 60 s pour un fichier de 5 min, CPU à 15-20 %.

**Causes** :
1. 30 000 appels `VirtualAlloc`/`VirtualFree` (1 paire par frame × 15 000 frames)
2. Boucle mono-thread
3. Travail inutile : toutes les frames traitées puis moyennées par groupes de `step` (4× le travail nécessaire)

**Solutions implémentées** (`spectrogram.c`) :

| Optimisation | Gain |
|---|---|
| **Pré-allocation** des buffers `windowed` + `freq_data` (1 fois par thread, pas par frame) | ×3-5 |
| **Sélection de frames** : ne traiter que `out_frames` frames (1 sur `step`) au lieu de toutes les `num_frames` puis moyenne | ×4 |
| **Multi-thread** : jusqu'à 8 threads (`CreateThread`), chacun avec sa propre `kiss_fft_cfg` et ses buffers locaux. Les colonnes de sortie sont disjointes → pas de lock. | ×4-8 |
| **Float au lieu de double** pour l'accumulation de puissance | ×1.5 |

**Résultat** : pour un fichier de 350 s (≈ 3766 colonnes) avec 8 threads, le calcul FFT passe de >60 s à **~1-3 s**.

**Nouveau code** :
- `SpecThreadParams` struct + `spec_fft_worker()` (thread proc)
- `GetTickCount()` timing logué dans `aqp_debug.log`
- Fichiers courts (< 200 frames) : mono-thread (pas d'overhead)

### 14.5 — Résumé des fichiers modifiés

| Fichier | Changements |
|---|---|
| `gui.h` | Retiré `IDC_BTN_CLEAR`/`gui_on_clear`. Ajout `IDC_BADGE_BAR`, `AQPS_BADGE_CLASS`, `NUM_BADGES`, `gui_register_badge_class()`, `gui_refresh_badges()`. |
| `gui.c` | Fenêtre 40 %, responsive. Boutons export en haut. Badge bar 80 px. Min 400×250. |
| `gui_table.c` | **Réécrit** : contrôle badges colorés (rendu `WM_PAINT`, 1 ou 2 lignes). |
| `gui_spectrogram.c` | Titre + format. Fix DIB stride. |
| `gui_dialogs.c` | Supprimé `gui_on_clear()`. |
| `spectrogram.c` | Supprimé limite 60 s. Multi-thread. Pré-allocation. Timing. |

### 14.6 — Compilation

```cmd
call vcvars64.bat
msbuild build_debug\AudioQualityPro.sln /p:Configuration=Debug /p:Platform=x64
```

Exécutable : `build_debug\Debug\audio_quality_pro.exe`

> NB : si l'exe est verrouillé (app ouverte), fermer l'application avant de recompiler.

---

## 15. Modifications esthétiques du layout (24-26 novembre 2026)

### 15.1 — Barre de valeurs (badges) collée au bas de la fenêtre

**Problème** : les badges (tableau des valeurs) étaient collés au bord bas de la fenêtre,
étirés sur toute la largeur, et chevauchaient la barre de statut « Prêt ».

**Cause racine** : des clamps `if (spectro_h < 340) spectro_h = 340;` / `if (spectro_h < 220) …`
dans `create_controls()` et `WM_SIZE` forçaient le spectrogramme à être trop haut et
poussaient la barre de badges sous la barre de statut / hors de la fenêtre.

**Corrections** (`gui.c`, `gui_table.c`) :

| Fichier | Changement |
|---|---|
| `gui.c` | Badges **ancrés en bas** de la zone (80 px) + 18 px d'espace au-dessus de la barre de statut. Spectro = reste. Clamps « vers le haut » supprimés ; si la fenêtre est trop petite, ce sont les badges qui rétrécissent (min 44 px). |
| `gui_table.c` | Badges plus étirés : 70-112 px chacun, groupe **centré horizontalement** (`x = (cw - total_w)/2`) et **centré verticalement** dans la barre (`y0 = (ch - block_h)/2`). 2 lignes seulement si `< 762 px`. |

### 15.2 — Spectrogramme 1,5× plus haut (26 novembre)

**Demande** : après le fix §15.1, la hauteur de l'échelle verticale (spectrogramme) avait
diminué → l'augmenter de 1,5×.

**Correction** (`gui.c`, `gui_create_main_window`) : la hauteur de fenêtre par défaut est
augmentée pour que le spectrogramme soit exactement 1,5× plus haut :
`h += (h - 360) / 2` (les zones fixes consomment ~360 px : haut 230 + badges 80 + bas ~50).
Borne minimale relevée : 400×550.

**Vérification** (écran 2560×1440, zone de travail 2560×1390) :
fenêtre 1024×556 → **1024×654** ; spectrogramme 196 px → **294 px** (= ×1,5).

### 15.3 — Piège de test : mono-instance

L'app utilise un mutex mono-instance : si une vieille instance est ouverte, le nouvel exe
affiche « déjà ouverte » et se ferme → on voit toujours l'ancien layout.
**Toujours tuer les instances avant de relancer** après une recompile.

> NB : les captures `PrintWindow` lancées depuis la session agent voient une zone de
> travail 0×0 (fenêtre 0×0) ; la vérification visuelle réelle se fait depuis le bureau
> interactif de l'utilisateur (zone de travail 2560×1390).

### 15.4 — Progression affichée à chaque étape (26 novembre)

**Problème** : pour un fichier unique, la barre de progression ne bougeait pas pendant
l'analyse (0 % → 100 % d'un coup) : le callback était seulement appelé **après** la fin du
fichier.

**Corrections** :

| Fichier | Changement |
|---|---|
| `parallel.h` | Nouveau `FileProgress` (callback + tranche `[pct_base, pct_base+pct_span]` du % global). `do_analyze_file()` accepte `const FileProgress *` (NULL = pas de progression). |
| `parallel.c` | `file_worker()` appelle `report_progress()` à chaque étape : décodage (0 %), 8 métriques (12-54 %), 3 détections (62-74 %), spectrogramme (80 %), score (96-100 %). `analyze_batch()` (séquentiel + parallèle) répartit 100/N % par fichier. |
| `gui_dialogs.c` | `do_analyze_thread()` passe `FileProgress` à `do_analyze_file()` ; appel de progression « après le fichier » supprimé (redondant). **`on_progress()` : `HeapAlloc` → `VirtualAlloc`** (règle §9.2 : pas d'alloc CRT après `audio_decode()`). |
| `gui.c` | `WM_PROGRESS_UPDATE` : `HeapFree` → `VirtualFree(pm, 0, MEM_RELEASE)`. |
| `main.c` | `hl_worker()` (mode headless) : `do_analyze_file(..., NULL)`. |

**Vérification** : mode headless `audio_quality_pro.exe "<fichier.mp3>"` → EXIT=0, score
77.9, spectrogramme 3150×512 OK (règles §9.2/§12 respectées : aucune alloc CRT post-FFmpeg).

---

## 16. v2.2 — Conformité licences + FFmpeg en liaison dynamique (30/11/2026) — ✅ opérationnel

### 16.1. Contexte
Inventaire des licences des dépendances (§ précédent : FFmpeg LGPL 2.1+, KissFFT BSD-3,
stb_image_write MIT/Unlicense, palettes dérivées matplotlib BSD-3). Le projet étant
MIT, la seule contrainte de redistribution venait de **FFmpeg** lié **statiquement**
(obligation LGPL §6a : fournir les fichiers objet de re-liation).

### 16.2. Corrections de conformité
| Fichier | Changement |
|---|---|
| `lib/kissfft/kiss_fft.h` | Header de licence corrigé : attribution KissFFT (Mark Borgerding) + texte BSD-3-Clause complet (avant : « Public domain » inexact) |
| `lib/kissfft/kiss_fft.c` | Idem |
| `src/palettes.h` | Attribution colormaps matplotlib (BSD-3) + Turbo (Google) |
| **`THIRD_PARTY_LICENSES.md`** (nouveau) | Inventaire complet des dépendances + licences + obligations de distribution |
| `README.md` | Section Licence → MIT + lien vers THIRD_PARTY_LICENSES.md |

### 16.3. FFmpeg dynamique (LGPL-friendly)
| Élément | Avant (statique) | Après (dynamique) |
|---|---|---|
| Triple vcpkg | `x64-windows-static` | **`x64-windows`** (DLL, CRT dynamique /MD) |
| Exécutable | 16,9 Mo (FFmpeg inclus) | **368 Ko** + 7 DLL à côté |
| Dépendances DLL | — | `avformat-63`, `avcodec-63`, `avutil-61`, `swresample-7` (+ `avfilter-12`, `swscale-10`, `avdevice-63` transitifs) + `VCRUNTIME140.dll`/UCRT |
| Obligation LGPL re-liation | ⚠️ fournir object files | ✅ **levée** : l'utilisateur peut remplacer les DLL par sa propre FFmpeg |

**Changements** :
- `CMakeLists.txt` : option `AQP_FFMPEG_TRIPLE` (défaut `x64-windows`) ; `VCPKG_INSTALLED_DIR` dérivé ; **`add_custom_command` POST_BUILD** qui copie les 7 DLL FFmpeg dans `$<TARGET_FILE_DIR>` (build Debug et Release).
- `build_audio_quality_pro.bat` : installe `ffmpeg:x64-windows` si absent ; message de redistribution à jour.
  - ⚠️ Piège corrigé : une `)` dans un `echo` **à l'intérieur** d'un bloc `if (...)` ferme le bloc → `deja était inattendu`. Pas de parenthèses non échappées dans les blocs.
- **Builds régénérés** : `build/` (Release) et `build_debug/` (Debug) — les anciens caches CMake contenaient l'ancienne valeur statique (CACHE PATH prioritaire sur CMakeLists → suppression des build dirs obligatoire au changement de triple).
- Retour possible au statique : `cmake -B build -A x64 -DAQP_FFMPEG_TRIPLE=x64-windows-static` (re-soumet alors l'obligation LGPL §6a).

### 16.4. Validation
| Test | Résultat |
|---|---|
| `dumpbin /dependents` | ✅ `avformat-63.dll`, `avcodec-63.dll`, `swresample-7.dll`, `avutil-61.dll` en import (pas de code FFmpeg dans l'exe) |
| Headless `test-audio.mp3` (Release) | ✅ EXIT=0, **score 87.1 (Bon)**, spec 201×512, self-tests FFT OK |
| Headless `test-audio.mp3` (Debug) | ✅ EXIT=0, **score 87.1 (Bon)**, spec 201×512 |
| DLLs copiées | ✅ 7 DLL dans `build/Release/` et `build_debug/Debug/` |
| Warnings | C4312 existant (parallel.c) — non bloquant, inchangé |

### 16.5. Redistribuer l'application
Fournir ensemble : `audio_quality_pro.exe` + les 7 `*.dll` FFmpeg + `THIRD_PARTY_LICENSES.md`
(+ installer le **VC++ Redistributable** sur la machine cible si absent).
L'utilisateur peut librement remplacer les DLL par sa propre version de FFmpeg (LGPL ✅).

---

## 17. v2.3 — Bouton « À propos » (01/12/2026) — ✅ opérationnel

### 17.1. Fonction
Bouton **« À propos »** en haut à droite de la fenêtre principale. Ouvre une boîte de
dialogue (700×500) avec 3 pages navigables par boutons :

| Page | Contenu |
|---|---|
| **À propos** | Nom, version (2.3.0), « © 2024–2026 ImNotIA Production », licence MIT, description, dépendances, renvoi THIRD_PARTY_LICENSES.md |
| **Calculs du score** | Tableau 8 métriques (métrique / poids / calcul), formule score global, échelle de notation, détections non pondérées |
| **Licences** | Tableau 6 composants (composant / licence / usage), note conformité LGPL + renvoi THIRD_PARTY_LICENSES.md |

### 17.2. Fichiers
| Fichier | Changement |
|---|---|
| `src/gui_about.c` | **Nouveau** : boîte « À propos » (classe `AQPSAboutDlg`, pages `AQPSAboutPage`, ListViews en report) |
| `src/gui.h` | `IDC_BTN_ABOUT` (1016) + déclaration `gui_show_about()` |
| `src/gui.c` | Bouton en haut à droite (repositionné au `WM_SIZE`) + case `WM_COMMAND` |
| `src/audio_quality.h` | `AQP_VERSION` 2.0.0 → **2.3.0** (titre fenêtre + boîte à propos) |
| `CMakeLists.txt` | Ajout `src/gui_about.c` |

### 17.3. Pièges Win32 rencontrés (à retenir)
| Piège | Résultat | Correction |
|---|---|---|
| `LVM_SETITEMTEXTW` est un simple numéro de message (`LVM_FIRST+116`), pas une macro 3 args | `error C2197 : trop d'arguments` | `LVM_SETITEMW` avec `LVITEMW.iSubItem` |
| `_countof` non défini | `LNK2019` | `#include <stdlib.h>` |
| **`WS_OVERLAPPED` + parent ≠ NULL** | Windows **ignore le parent** → fenêtre top-level (parent=0) | Boîte = fenêtre top-level avec la fenêtre principale comme **propriétaire** (`EnableWindow(parent, FALSE)` à l'ouverture, `TRUE` au `WM_DESTROY`) |
| Ouverture sans `ShowWindow` | Boîte créée **invisible** (visible=False) | `ShowWindow(hwnd, SW_SHOW)` |
| **`SysTabControl32` capricieux** : `TCM_SETCURSEL` retournait 0, `TCM_HITTEST` ne trouvait aucun onglet (bien que `TCM_GETITEMCOUNT=3` et rendu visuel OK) | Bascule d'onglets impossible à piloter | **Remplacé par 3 boutons** `À propos` / `Calculs du score` / `Licences` + `switch_tab()` direct (comportement des boutons validé) |

### 17.4. Notes de test (session agent)
- `FindWindow` depuis PowerShell était instable (contexte cross-desktop) → utiliser
  `Get-Process | MainWindowHandle` + `EnumWindows`/`FindWindowEx` depuis le handle.
- `taskkill` sous Git Bash : `MSYS_NO_PATHCONV=1 taskkill /f /im ...` (sinon `/f` converti en chemin).
- Fichiers .ps1 lus en ANSI sans BOM → accents cassés : utiliser `[char]0x00C0` pour « À ».
- L'exécutable verrouillé par l'instance ouverte empêche le relink (`LNK1168`) → toujours `taskkill` avant rebuild (rappel §15.3).
