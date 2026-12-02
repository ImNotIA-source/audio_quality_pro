# Licences des bibliothèques tierces — audio_quality_pro

Ce fichier récapitule toutes les bibliothèques tierces utilisées par
`audio_quality_pro` et leurs licences. Le code original du projet est sous
licence **MIT** (voir [LICENSE](LICENSE)).

---

## 1. FFmpeg 9.0.2 — **LGPL 2.1+** (double-licence LGPL / GPL)

**Rôle** : décodage audio (MP3, WAV, etc.) et rééchantillonnage.

**Bibliothèques FFmpeg liées** (build vcpkg `x64-windows-static`, 9.0.2) :

| Bibliothèque | Licence |
|---|---|
| libavcodec | LGPL 2.1+ |
| libavformat | LGPL 2.1+ |
| libavutil | LGPL 2.1+ |
| libswresample | LGPL 2.1+ |
| libswscale | LGPL 2.1+ |
| libavfilter | LGPL 2.1+ |
| libavdevice | LGPL 2.1+ |

> FFmpeg est distribué sous double licence **LGPL 2.1 ou ultérieure** /
> **GPL 3 ou ultérieure**. Le build vcpkg standard est LGPL-compatible.

**Mode de liaison : DYNAMIQUE (DLL)** — depuis la v2.2, `audio_quality_pro` est
lié contre les **import libraries** de FFmpeg et les DLL sont distribuées à côté
de l'exécutable (copie automatique au build, voir `CMakeLists.txt`).

**Obligations LGPL (liaison dynamique)** :

1. **Remplacement des DLL** : ✅ satisfait par construction — l'utilisateur peut
   remplacer les `av*-*.dll` / `sw*-*.dll` par sa propre version de FFmpeg
   (c'est l'exigence « re-liation » du LGPL §4/§6, remplie par la DLL).
2. **Notice** : inclure ce fichier (ou le texte de la licence LGPL 2.1) avec
   la distribution.
3. **Changements** : si vous modifiez du code FFmpeg, communiquer les
   modifications (non applicable ici : FFmpeg vcpkg non modifié).
4. **Runtime** : les DLL FFmpeg (`x64-windows`, CRT dynamique) nécessitent le
   **VC++ Redistributable** sur la machine cible (présent sur tout système avec
   Visual Studio / apps MS récentes).

> ⚠️ Si vous repassez en **liaison statique**
> (`-DAQP_FFMPEG_TRIPLE=x64-windows-static`), l'obligation de fournir les
> **fichiers objet** de re-liation s'applique à nouveau (LGPL §6a).

Texte complet de la licence LGPL 2.1 : <https://www.gnu.org/licenses/old-licenses/lgpl-2.1-standalone.html>
Texte complet de la licence GPL 3 : <https://www.gnu.org/licenses/gpl-3.0.html>

---

## 2. KissFFT — **BSD 3-Clause**

**Rôle** : FFT du spectrogramme et de la métrique de cutoff frequency.

**Fichiers** : [`lib/kissfft/kiss_fft.h`](lib/kissfft/kiss_fft.h),
[`lib/kissfft/kiss_fft.c`](lib/kissfft/kiss_fft.c)

> Copyright (c) 2003-2010 Mark Borgerding
> (http://www.portaudio.com/archives/kissfft/)
>
> Modified for audio_quality_pro — Copyright (c) 2026 audio_quality_pro.

```
Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice,
       this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright
       notice, this list of conditions and the following disclaimer in the
       documentation and/or other materials provided with the distribution.
    3. Neither the name of the copyright holder nor the names of its
       contributors may be used to endorse or promote products derived from
       this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE).
```

---

## 3. stb_image_write v1.16 — **MIT / Unlicense** (au choix)

**Rôle** : écriture de PNG en mode headless (dump `AQP_PNG`).

**Fichier** : [`lib/stb/stb_image_write.h`](lib/stb/stb_image_write.h)
(les deux textes de licence sont inclus en fin de fichier)

```
Copyright (c) 2017 Sean Barrett  http://nothings.org/stb/

ALTERNATIVE A - MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

ALTERNATIVE B - Public Domain (www.unlicense.org)

This is free and unencumbered software released into the public domain.
```

---

## 4. Colormaps (Inferno, Magma, Viridis) — **BSD 3-Clause** (matplotlib)

**Rôle** : palettes de rendu du spectrogramme (ré-implémentation par points
d'ancrage dans [`src/palettes.h`](src/palettes.h)).

> Copyright (c) 2009-2022 The matplotlib development team
> (https://matplotlib.org) — BSD-3-Clause.
>
> Turbo : colormaps dérivés du travail de Google
> (https://ai.googleblog.com/2019/08/using-bigdata-to-mathematically-choose.html).

---

## 5. Composants Microsoft — **licences propriétaires**

Ces composants font partie du système d'exploitation ou du SDK Windows et ne
sont pas redistribués dans l'archive source :

| Composant | Rôle | Licence |
|---|---|---|
| Windows API (gdi32, user32, comctl32, comdlg32, ole32, oleaut32, shlwapi, winmm, uuid, version, secur32, ws2_32, bcrypt, crypt32…) | GUI, dessin, threads, drag & drop | EULA Windows (propriétaire) |
| UCRT / CRT (ucrtbase) | Runtime C | Propriétaire Microsoft (VC++ Redistributable) |
| MSVC runtime | Runtime compilateur | Propriétaire Microsoft |

---

## 6. Outils de build (non distribués avec l'exécutable)

| Outil | Version | Licence |
|---|---|---|
| CMake | 3.31.6 | BSD-3-Clause |
| vcpkg | 2026-09-26 | MIT |
| Visual Studio / Build Tools / Windows SDK | 2022 / 10.0.26100 | Propriétaire Microsoft |

---

## Résumé des obligations de distribution

| Licence | Composants | Obligation principale |
|---|---|---|
| **LGPL 2.1+** | FFmpeg | ✅ Liaison dynamique : distribuer les DLL avec l'exe + notice (remplacement des DLL possible) |
| **BSD-3-Clause** | KissFFT, palettes matplotlib | Notice de copyright (déjà dans les fichiers) |
| **MIT / Unlicense** | stb_image_write | Notice de copyright (déjà dans le fichier) |
| **Propriétaire** | Windows API, UCRT, MSVC | Aucun (composants système, non redistribués) |
| **MIT** | Code du projet | Libre, avec notice |

> **Usage interne** : aucune obligation particulière.
> **Redistribution** : distribuer l'exe **avec ses DLL FFmpeg** + ce fichier de
> notices + (le cas échéant) le VC++ Redistributable (cf. §1).
