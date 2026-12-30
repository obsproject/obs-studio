# Report di analisi prestazioni e risorse — OBS Studio

Repository: `https://github.com/obsproject/obs-studio` (checkout in `D:\dev\obs-studio`)
Commit analizzato: `e34d7ce62` (master, 2026-11-22), con i tre submodule inizializzati.

---

## 1. Panoramica del progetto

### 1.1 Struttura delle directory

| Cartella | Contenuto |
|---|---|
| `libobs/` | Core C: gestione sorgenti, scene, transition, filter, audio, video, encoder, output, service, proprietà, profiler; sottocartelle `media-io/` (I/O audio/video, resampler, scaler, frame), `graphics/` (API grafica astratta, shader, effect, texture), `audio-monitoring/` (mix di monitoraggio), `util/` (darray, deque, bmem, dstr, threading, task, serializer, SIMDe) |
| `libobs-d3d11/`, `libobs-opengl/`, `libobs-metal/`, `libobs-winrt/` | Backend di rendering per piattaforma (D3D11 e WinRT su Windows, OpenGL su Windows/Linux, Metal su macOS) |
| `plugins/` | ~45 moduli: cattura (`win-capture`, `win-dshow`, `win-wasapi`, `linux-*`, `mac-*`, `decklink`, `aja`), codifica (`obs-x264`, `obs-ffmpeg`, `obs-nvenc`, `obs-qsv11`, `coreaudio-encoder`), filtri/audio (`obs-filters`, `nv-filters`, `obs-transitions`), output (`obs-outputs`, `obs-webrtc`), sorgenti (`image-source`, `text-freetype2`, `obs-text`, `obs-browser`), servizi (`rtmp-services`) |
| `frontend/` | Applicazione Qt6 (`obs64.exe`), API frontend (`obs-frontend-api`), gestione profili/scene/UI |
| `shared/` | Codice condiviso tra core e frontend (scripting Lua/Python via SWIG, qt widget, file-updater, bpm) |
| `cmake/`, `deps/`, `test/` | Script CMake (bootstrap, common, finders, per-OS), dipendenze vendored in-tree (`libcaption`, `w32-pthreads`, `glad`, `json11`, `blake2`, `libdshowcapture`), test |

### 1.2 Moduli principali e flusso dati

- **Cattura**: ogni plugin registra un `obs_source_info` (`OBS_SOURCE_TYPE_INPUT`, flag `OBS_SOURCE_VIDEO`/`OBS_SOURCE_AUDIO`/`OBS_SOURCE_ASYNC`). I frame entrano nel core tramite `obs_source_output_video`/`obs_source_output_audio` (`libobs/obs-source.c`) o vengono generati dal tick `poll`/`audio_callback` delle sorgenti sincrone.
- **Mixer audio**: `libobs/media-io/audio-io.c` è il thread audio (~100 Hz, blocchi da 1024 campioni); `libobs/obs-audio.c` costruisce l'ordine di rendering audio, renderizza le sorgenti, applica i filtri audio e somma i segnali nei 6 mix (`MAX_AUDIO_MIXES`) e 8 canali (`MAX_AUDIO_CHANNELS`). `libobs/audio-monitoring/monitoring-mix.c` gestisce il mix di monitoraggio locale con FIFO SPSC.
- **Rendering / composizione**: `libobs/obs-video.c` gestisce il thread video e il loop `video_sleep`, `obs-canvas.c` e `obs-source.c` tengono l'albero delle sorgenti/filtri, `libobs/graphics/` espone l'API `gs_*` implementata dai backend; il backend D3D11 è in `libobs-d3d11/d3d11-subsystem.cpp`, `d3d11-shader.cpp`.
- **Codifica**: `libobs/obs-encoder.c` e `obs-video-gpu-encode.c` inviano i frame ai plugin encoder; il pacchetto codificato passa da `libobs/obs-output.c` (`interleave_packets`) agli output (RTMP, MP4, ecc.).
- **Plugin API**: `libobs/obs-module.h`, `obs-source.h`, `obs-encoder.h`, `obs-output.h`, `obs-data.h`, `obs-properties.h`, `graphics/graphics.h`; i moduli sono caricati come DLL/SO e registrati tramite `obs_register_source/encoder/output/service`. La lista dei moduli compilati è generata in `libobs/obs-core-modules.c` da `plugins/CMakeLists.txt`.

### 1.3 Sistema di build e dipendenze

- **CMake** (`cmake_minimum_required(VERSION 3.28...3.30)`), root `CMakeLists.txt` + `CMakePresets.json`. Su Windows: generator `Visual Studio 18 2026`, C17/C++17, Windows SDK >= 10.0.20348, `/MP`, IPO/LTCG attivo in Release/MinSizeRel, `CMAKE_COMPILE_WARNING_AS_ERROR` di default `ON`.
- `cmake/windows/architecture.cmake` esegue una configurazione annidata per l'architettura figlia (`build_x86` per x64, `build_x64` + `build_x86` per ARM64), necessaria per i binari hook a 32 bit.
- **Dipendenze**: nessun vcpkg. `cmake/windows/buildspec.cmake` + `cmake/common/buildspec_common.cmake` scaricano automaticamente gli `obs-deps` precompilati (e Qt6 / CEF a seconda delle opzioni) nella cartella `.deps` del sorgente, con versioni/hash definiti nel preset nascosto `dependencies` di `CMakePresets.json` (per Windows x64: `obs-deps 2026-10-23`, Qt6 `2026-10-23`, CEF `7871 rev 2`). Il resto è risolto dai moduli in `cmake/finders/` o vendored in `deps/`.
- Opzioni principali: `ENABLE_FRONTEND`, `ENABLE_SCRIPTING`, `ENABLE_HEVC`, `ENABLE_CORE_MODULES`, `ENABLE_BROWSER`, `ENABLE_WEBSOCKET`, `ENABLE_VLC`, `ENABLE_QSV11`, `ENABLE_NVENC`, `ENABLE_AJA`, `ENABLE_DECKLINK`, ecc.
- **Verifica locale già effettuata**: configurazione riuscita con `-DENABLE_FRONTEND=OFF -DENABLE_BROWSER=OFF -DENABLE_SCRIPTING=OFF -DENABLE_VLC=OFF` (MSVC 14.52, SDK 10.0.26100.0, CMake 4.5.2) e build di baseline del target `libobs` (`obs.dll`) riuscita. Il preset `windows-x64` richiede il toolset 14.44, non installato su questa macchina (presente solo 14.52), quindi per le verifiche si usa il generator senza pin del toolset.

### 1.4 Punti critici per le prestazioni

1. **Thread audio ~100 Hz**: esegue 1024 campioni per tick su 6 mix × 8 canali, con costruzione dell'albero di rendering e molteplici lock per sorgente; è il percorso a più alta frequenza e più sensibile a jitter/CPU.
2. **Thread video 30–240 Hz**: loop `video_sleep`, aggiornamento stato D3D11/OpenGL per draw, gestione encoder e sincronizzazione dei frame.
3. **Per-frame GDI / cattura finestra**: copie di frame, gestione cursore, hook grafici.
4. **Codifica e muxing**: copia dei piani dei frame, interleave dei pacchetti, I/O su disco/socket sotto mutex.
5. **Build/risorse di sviluppo**: configurazione annidata, download di Qt6 anche con frontend disabilitato, copies incondizionate nei post-build.

---

## 2. Punti migliorabili (file/modulo, motivo, rischio)

Rischio: **B** = basso (modifica locale, semantica equivalente, facile verifica), **M** = medio (richiede attenzione a concorrenza/stato o più file), **A** = alto (rifattorizzazione architetturale o impatto potenziale sul comportamento).

### 2.1 Audio / core (`libobs`)

| # | File / modulo | Motivo del possibile miglioramento | Rischio | Da implementare |
|---|---|---|---|---|
| A1 | `libobs/media-io/audio-io.c` — `input_and_output`, `clamp_audio_output`, `do_audio_output` | A ogni tick (~100 Hz) vengono azzerati tutti i 6 mix (`6×8×1024` float ≈ 196 KiB), clamps e `do_audio_output` per tutti i mix anche se `active_mixes` ne conta tipicamente 1–2; inoltre `buffer_unclamped` viene copiato anche quando nessun input usa `allow_clipping`. | **B** | **Sì** |
| A2 | `libobs/obs-audio.c` — `mix_audio`, `audio_callback` | `mix_audio` itera tutti e 6 i mix per ogni nodo radice, anche quelli non attivi nel bitmask `mixers` già calcolato da `audio-io.c`; in configurazioni tipiche il 67–83% delle addizioni è sprecato. | **B** | **Sì** |
| A3 | `libobs/audio-monitoring/monitoring-mix.c` — `monitoring_mix_do_mixing` | `memset` azzera sempre 8 canali × 256 frame (8 KiB) anche con 2 canali attivi, e solo i canali `0..channels-1` vengono poi letti/scritti. | **B** | **Sì** |
| A4 | `libobs/obs-audio.c` — `push_audio_tree`, `push_audio_tree2` | Ricostruzione da zero dell'ordine audio a ogni tick con `da_find` lineare (O(S²) sul numero di sorgenti) per rilevare duplicati. | **M** (richiede indice/stamp per sorgente) | No |
| A5 | `libobs/obs-audio.c` — `audio_callback`, `calc_min_ts`, `discard_audio` | Fino a quattro attraversamenti completi della lista `first_audio_source` per tick, con lock/unlock di `audio_buf_mutex` su sorgenti senza dati; unificabile in meno passate. | **M** | No |
| A6 | `libobs/obs-source.c` — `allocate_audio_output_buffer`, `process_audio_source_tick` | Ogni sorgente audio/composita alloca 192 KiB (`6×8×1024` float) e azzera/copia fino a 5 mix inutilizzati per tick; ridurre ai canali effettivi richiede coordinare `obs_source_get_audio_mix` che assume tutti i puntatori non NULL. | **M/A** | No |
| A7 | `libobs/obs-source.c` — `apply_audio_actions`, `multiply_vol_data` | Con azioni audio pendenti vengono eseguiti 1024×canali moltiplicazioni anche quando il volume è costante per l'intero blocco (o uguale a 1.0). | **B/M** | No (più delicato da validare tanpa test audio) |
| A8 | `libobs/util/darray.h` — `darray_ensure_capacity` | Copia `element_size * dst->capacity` byte (inclusa la coda non inizializzata) invece di `element_size * dst->num`; per elementi grandi causa copie eccessive e lettura di memoria non inizializzata. | **B** | **Sì** |
| A9 | `libobs/util/darray.h` — `darray_move_item`, `darray_swap` | `malloc`/`free` per scambiare un singolo elemento; sostituibile con buffer di stack (con fallback per elementi grandi). | **B** | No (impatto minore) |
| A10 | `libobs/obs-video.c` — `video_sleep` | A ogni frame si scorrono i `ready_encoder_groups` con più operazioni atomiche di reference counting anche quando la lista è vuota; basta un early-out sotto lock o riferimenti forti. | **B/M** | No (richiede analisi del ciclo di vita degli encoder group) |
| A11 | `libobs/obs-output.c` — `interleave_packets`, `send_interleaved` | Copia/allocazione per pacchetto anche senza delay attivo e inserimento/estrazione lineare con `memmove` nella coda di interleave. | **M/A** | No |

### 2.2 Rendering e backend grafici

| # | File / modulo | Motivo del possibile miglioramento | Rischio | Da implementare |
|---|---|---|---|---|
| G1 | `libobs-d3d11/d3d11-shader.cpp` — `gs_shader::UploadParams` | Ogni draw alloca e riempie un nuovo `std::vector<uint8_t> constData` con `insert()` per padding/dati, invece di riutilizzare un buffer membro dello shader. | **B** | **Sì** |
| G2 | `libobs-d3d11/d3d11-subsystem.cpp` — `UpdateViewProjMatrix`, `clear_textures` | Ricalcola e invia la matrice view-proj a ogni draw anche se invariata; `PSSetShaderResources` azzera tutte le texture anche quando non ne era legata alcuna. | **B/M** | No (richiede tracciamento stato valido su tutti i path) |
| G3 | `libobs-opengl/gl-shader.c`, `gl-vertexbuffer.c`, `gl-subsystem.c` | Ri-upload di tutti gli uniform per draw con `glGetError` dopo ogni uniform (stall della pipeline), ri-specificazione VAO/attributi e ricalcolo view-proj/`glFrontFace` a ogni draw. | **M** | No (backend non usato sulla configurazione Windows corrente; richiede test GPU) |
| G4 | `plugins/win-capture/dc-capture.c` — `draw_cursor` | `CopyIcon` + `GetIconInfo` + `DeleteObject` a ogni frame con cursore visibile, mentre `DrawIconEx` può usare direttamente `ci.hCursor` (già cached in `cursor-capture.c`). | **B/M** | No (dipende da semantica hotspot/GDI da verificare a runtime) |

### 2.3 Plugin, filtri, codifica e output

| # | File / modulo | Motivo del possibile miglioramento | Rischio | Da implementare |
|---|---|---|---|---|
| P1 | `plugins/obs-filters/noise-suppress-filter.c` — `process_speexdsp`, `noise_suppress_update` | `SPEEX_PREPROCESS_SET_NOISE_SUPPRESS` viene chiamato per ogni canale a ogni blocco da 10 ms, ma `suppress_level` cambia solo quando l'utente modifica le impostazioni. | **B** | **Sì** |
| P2 | `plugins/obs-ffmpeg/obs-ffmpeg-video-encoders.c` — `copy_data` (e copie analoghe in `obs-ffmpeg-output.c`, `obs-ffmpeg-vaapi.c`) | Copia dei piani riga per riga anche quando `frame_rowsize == pic_rowsize` (caso normale), invece di un singolo `memcpy` per piano. | **B** | **Sì** (sul percorso principale `obs-ffmpeg-video-encoders.c`) |
| P3 | `plugins/obs-outputs/rtmp-windows.c` — `write_data` | `write_buf_mutex` tenuto durante il `RTMPSockBuf_Send` bloccante, bloccando il produttore lato encoder in `rtmp-stream.c`. | **M** | No (invarianti di lock/concorrenza delicate) |
| P4 | `plugins/obs-ffmpeg/texture-amf.cpp` — `amf_encode_base` | `add_roi()` rieseguito a ogni retry di `AMF_INPUT_FULL`, sebbene `SubmitInput` non abbia consumato la superficie. | **B/M** | No (richiede hardware AMD per test) |
| P5 | `plugins/obs-outputs/mp4-output.c` — `mp4_output_packet` | `out->mutex` tenuto durante `submit_packet()` (scritture su disco) e il flush dei buffer divisi. | **A** | No |

### 2.4 Build system e consumo di risorse in fase di sviluppo

| # | File / modulo | Motivo del possibile miglioramento | Rischio | Da implementare |
|---|---|---|---|---|
| B1 | `cmake/windows/helpers.cmake` — `_target_install_obs` e `target_install_resources` | Usa `cmake -E copy` / `copy_directory` incondizionati nei POST_BUILD (riscrive DLL, PDB ~6 MB e interi alberi `data/` a ogni build, aggiornando i timestamp). `copy_if_different` evita I/O ridondante ed è già usato in `_bundle_dependencies`. | **B** | **Sì** |
| B2 | `cmake/windows/buildspec.cmake` | Scarica Qt6 (~249 MB zip, ~1,09 GB estratti) anche con `ENABLE_FRONTEND=OFF`; conserva gli zip dopo l'estrazione (~314 MB); `file(DOWNLOAD)` seriale senza timeout. | **B/M** | No (modifica al comportamento di setup/build, non al runtime) |
| B3 | `cmake/windows/architecture.cmake` | Configurazione annidata obbligatoria a ogni configure x64/ARM64 con percorsi hardcoded (`build_x86`, `build_x64`), che causa race su configure paralleli e raddoppia il costo di configure. | **M/A** | No (architettura di build intenzionale per gli hook a 32 bit) |
| B4 | `cmake/common/compiler_common.cmake`, `cmake/windows/compilerconfig.cmake` | `CMAKE_COMPILE_WARNING_AS_ERROR` default `ON`, IPO/LTCG in Release, nessun unity build e PCH limitati: aumentano tempo/memoria di compilazione, specialmente con toolset più nuovi di quello pinnato. | **B** (impostazioni di build) | No (scelta di policy del progetto) |

---

## 3. Sintesi della decisione

Il report individua **miglioramenti concreti, localizzati e a basso rischio**, sia nel percorso caldo audio (A1, A2, A3, A8), sia nel renderer D3D11 (G1), sia nei plugin (P1, P2), sia nella build (B1).

Vengono quindi implementati, **con un commit separato e verifica di compilazione per ciascuno**, i seguenti 8 interventi, tutti a comportamento utente invariato:

1. **A1** — `libobs/media-io/audio-io.c`
2. **A2** — `libobs/obs-audio.c`
3. **A3** — `libobs/audio-monitoring/monitoring-mix.c`
4. **A8** — `libobs/util/darray.h`
5. **G1** — `libobs-d3d11/d3d11-shader.cpp`
6. **P1** — `plugins/obs-filters/noise-suppress-filter.c`
7. **P2** — `plugins/obs-ffmpeg/obs-ffmpeg-video-encoders.c`
8. **B1** — `cmake/windows/helpers.cmake`

I restanti punti sono stati valutati ma esclusi perché richiedono modifiche più invasive, test hardware specifici o possono alterare invariants delicati (concorrenza, ciclo di vita degli encoder, stato grafico).
