# The UI is a shared object, the bar's Qnx/Cascades entry point: the launcher's /bin/cascades (already holding
# Cascades and Qt) loads it and calls its exported main(). Built by scripts/build-app.sh, out of tree in build/ui.
TEMPLATE = lib
TARGET = hyperberry
CONFIG += qt warn_on release plugin
QT += declarative network sql gui
HEADERS += src/MessagePage.h
HEADERS += src/MessageIndex.h src/OutboxIndex.h
SOURCES += src/MessageIndex.cpp
contains(CONFIG, live_timings): DEFINES += HB_LIVE_TIMINGS
HEADERS += src/MessageRead.h src/MessageReader.h
SOURCES += src/MessageReader.cpp src/MessagePrepare.cpp src/MessageLoading.cpp
SOURCES += src/MediaPreview.cpp src/MediaTask.cpp src/MessagePreviews.cpp
HEADERS += src/MediaPreview.h src/MediaTask.h
contains(CONFIG, page_timings): DEFINES += HB_PAGE_TIMINGS
# QtGui links anyway (QtDeclarative needs it); QImage and QImageReader make the photo previews and sent
# thumbnails, since the engine decodes no picture.
LIBS += -lbbcascades -lbbdevice -lbbdata -lbbsystem -lbbplatform -lbb -lbbutilityi18n -lslog2 -lbbpim -lbps -lasound -laudio_manager -lscreen -lcamapi
QMAKE_LFLAGS += -Wl,-rpath-link,$${QNX_DIR}/$${QNX_CPUDIR}/usr/lib/qt4/lib
# Loaded into a process that already holds the system's libraries, our globals (libwebp, qrcodegen, our classes)
# would bind to a same-named symbol loaded before us; -Bsymbolic binds our references to our own definitions.
QMAKE_LFLAGS += -Wl,-Bsymbolic
QMAKE_CXXFLAGS += -Wno-psabi
# NEON: libwebp decodes 1.3-2.4x faster and Nv12Rotate.h turns video frames 2-3.5x faster. The spec's
# -fstack-protector-all becomes plain -fstack-protector (functions with local buffers keep their guard): 6-14% more on libwebp.
QMAKE_CFLAGS += -mfpu=neon
QMAKE_CXXFLAGS += -mfpu=neon
QMAKE_CFLAGS -= -fstack-protector-all
QMAKE_CXXFLAGS -= -fstack-protector-all
# gcc 4.8.3 and C++11. The spec's qcc -Vgcc_ntoarmv7le takes the NDK's default, gcc 4.6.3, whose C++11 is partial.
# 4.8.3 ships in the same NDK with GNU libstdc++ only, and Qt and Cascades are built against Dinkumware (libcpp.so.4):
# so C++ is compiled by 4.8.3's _cpp variant (Dinkumware's headers) and linked against 4.6.3's Dinkumware library, the one
# Qt and Cascades load: one standard library in the process. gnu++11, not c++11: strict ISO hides POSIX calls.
QMAKE_CC = qcc -V4.8.3,gcc_ntoarmv7le
QMAKE_CXX = qcc -V4.8.3,gcc_ntoarmv7le_cpp
QMAKE_LINK = $$QMAKE_CXX
QMAKE_LINK_SHLIB = $$QMAKE_CXX
QMAKE_LINK_C = $$QMAKE_CC
QMAKE_LINK_C_SHLIB = $$QMAKE_CC
QMAKE_CXXFLAGS += -std=gnu++11
LIBS += -L$$(QNX_TARGET)/armle-v7/lib/gcc/4.6.3 -lcpp

SOURCES += src/main.cpp src/EngineLink.cpp src/Outbox.cpp src/ChatListModel.cpp src/ChatListModelInfo.cpp src/CallsModel.cpp src/StoriesModel.cpp src/EmojiModel.cpp src/MessageModel.cpp src/MessageModelMerge.cpp src/MessageRows.cpp src/MessageCards.cpp src/ChatRows.cpp src/MessageCard.cpp src/MessageCardParts.cpp src/MessageCardActions.cpp src/MessageCardBubbles.cpp src/Albums.cpp src/MessageKinds.cpp src/Polls.cpp src/Pins.cpp src/ChatController.cpp src/ChatControllerPresence.cpp src/ChatControllerGroup.cpp src/ChatControllerTranslate.cpp src/ContactBook.cpp src/ContactInfo.cpp src/ContactPicker.cpp src/MapChooser.cpp src/MediaData.cpp src/MediaOpener.cpp src/QrImage.cpp src/Waveform.cpp src/OpenRequests.cpp src/HubCard.cpp src/Invites.cpp src/Profile.cpp src/Settings.cpp src/MemoryPatch.cpp src/TextMenu.cpp src/Sticker.cpp src/StickerPlayer.cpp src/StickerPicker.cpp src/StickerGrid.cpp src/CallAudio.cpp src/CallVideo.cpp src/CallVideoLink.cpp src/LinkIo.cpp src/Proximity.cpp src/VideoDecoder.cpp src/VideoFormat.cpp src/VideoOutput.cpp src/VideoWindow.cpp src/CameraEncoder.cpp $$PWD/../lib/qrcodegen/qrcodegen.c
HEADERS += src/EngineLink.h src/StartingCall.h src/Outbox.h src/ChatListModel.h src/CallsModel.h src/StoriesModel.h src/EmojiModel.h src/emojiTable.h src/emojiNames.h src/EmojiSearch.h src/drawable.h src/flagCodes.h src/MessageModel.h src/MessageCards.h src/ChatRows.h src/MessageCard.h src/CardStyle.h src/Albums.h src/MessageKinds.h src/Polls.h src/Pins.h src/ChatController.h src/ContactBook.h src/ContactInfo.h src/ContactPicker.h src/MapChooser.h src/MediaData.h src/MediaOpener.h src/Moves.h src/dates.h src/colors.h src/QrImage.h src/Waveform.h src/OpenRequests.h src/HubCard.h src/Invites.h src/Profile.h src/Settings.h src/MemoryPatch.h src/TextMenu.h src/Sticker.h src/StickerPlayer.h src/StickerPicker.h src/StickerGrid.h src/sizes.h src/CallAudio.h src/CallPlayout.h src/CallVideo.h src/LinkIo.h src/Proximity.h src/VideoDecoder.h src/VideoWindow.h src/Nv12Rotate.h src/CameraEncoder.h
# One class per bubble and the link preview.
SOURCES += $$files($$PWD/src/*Bubble.cpp) $$files($$PWD/src/LinkPreview.cpp)
HEADERS += $$files($$PWD/src/*Bubble.h) $$files($$PWD/src/LinkPreview.h)

DESTDIR = app
OBJECTS_DIR = obj
MOC_DIR = moc

# qrcodegen is C99, fetched by scripts/fetch-qrcodegen.sh.
INCLUDEPATH += $$PWD/../lib/qrcodegen
QMAKE_CFLAGS += -std=c99

# The OpenMAX IL headers of VideoDecoder, fetched by scripts/fetch-omxil.sh; the core itself is
# dlopen()ed from the phone (/base/lib/libOmxCore.so), so nothing links.
INCLUDEPATH += $$PWD/../lib/omxil

# libwebp 1.4.0, fetched by scripts/fetch-libwebp.sh: the decoder only (the files of its makefile.unix's DEC_OBJS,
# DSP_DEC_OBJS and UTILS_DEC_OBJS) and the demuxer with the animation decoder. The sources include "src/..."
# (lib/libwebp) and <webp/decode.h> (lib/libwebp/src). Threads stay off (no WEBP_USE_THREAD). With -mfpu=neon
# __ARM_NEON__ is set and libwebp's NEON files decode; its SSE and MIPS files compile to empty stubs.
WEBP_DIR = $$PWD/../lib/libwebp
WEBP_DEC = alpha_dec buffer_dec frame_dec idec_dec io_dec quant_dec tree_dec vp8_dec vp8l_dec webp_dec
WEBP_DSP = alpha_processing alpha_processing_mips_dsp_r2 alpha_processing_neon alpha_processing_sse2 \
    alpha_processing_sse41 cpu dec dec_clip_tables dec_mips32 dec_mips_dsp_r2 dec_msa dec_neon dec_sse2 \
    dec_sse41 filters filters_mips_dsp_r2 filters_msa filters_neon filters_sse2 lossless \
    lossless_mips_dsp_r2 lossless_msa lossless_neon lossless_sse2 lossless_sse41 rescaler rescaler_mips32 \
    rescaler_mips_dsp_r2 rescaler_msa rescaler_neon rescaler_sse2 upsampling upsampling_mips_dsp_r2 \
    upsampling_msa upsampling_neon upsampling_sse2 upsampling_sse41 yuv yuv_mips32 yuv_mips_dsp_r2 \
    yuv_neon yuv_sse2 yuv_sse41
WEBP_UTILS = bit_reader_utils color_cache_utils filters_utils huffman_utils palette quant_levels_dec_utils \
    random_utils rescaler_utils thread_utils utils
for(f, WEBP_DEC): SOURCES += $$WEBP_DIR/src/dec/$${f}.c
for(f, WEBP_DSP): SOURCES += $$WEBP_DIR/src/dsp/$${f}.c
for(f, WEBP_UTILS): SOURCES += $$WEBP_DIR/src/utils/$${f}.c
SOURCES += $$WEBP_DIR/src/demux/demux.c $$WEBP_DIR/src/demux/anim_decode.c
INCLUDEPATH += $$WEBP_DIR $$WEBP_DIR/src

# rlottie needs C++14, so it is built with clang into libtgs.so, which exports only its C API (rlottie_capi.h);
# scripts/fetch-tgs.sh copies it and the headers into lib/tgs. The UI calls it as plain C; zlib (the phone's) unzips the .was.
INCLUDEPATH += $$PWD/../lib/tgs
LIBS += -L$$PWD/../lib/tgs -ltgs -lz

# lupdate reads the QML too.
CODECFORTR = UTF-8
CODECFORSRC = UTF-8
TRANSLATIONS = translations/hyperberry_it.ts \
    translations/hyperberry_fr.ts \
    translations/hyperberry_de.ts \
    translations/hyperberry_es.ts \
    translations/hyperberry_ru.ts \
    translations/hyperberry_uk.ts \
    translations/hyperberry_pl.ts \
    translations/hyperberry_hi.ts \
    translations/hyperberry_id.ts \
    translations/hyperberry_vi.ts
lupdate_only {
    SOURCES += assets/*.qml assets/errors.js
}
