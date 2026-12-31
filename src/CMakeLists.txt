add_library(voiceinput MODULE
  voiceinput-module.cpp
  speech_recognizer.cpp
  audio_capture.cpp
  history.cpp
)
set_target_properties(voiceinput PROPERTIES FCITX_ADDON TRUE)

target_link_libraries(voiceinput PRIVATE Fcitx5::Core)

if(PULSEAUDIO_FOUND)
  target_link_libraries(voiceinput PRIVATE ${PULSEAUDIO_LIBRARIES})
  target_include_directories(voiceinput PRIVATE ${PULSEAUDIO_INCLUDE_DIRS})
endif()

target_link_libraries(voiceinput PRIVATE CURL::libcurl)

if(VOICEINPUT_ENABLE_TINYASR)
  target_sources(voiceinput PRIVATE tiny_asr_backend.cpp)
  target_compile_definitions(voiceinput PRIVATE VOICEINPUT_WITH_TINYASR=1)
  target_include_directories(voiceinput PRIVATE ${TINYASR_INCLUDE_DIR})
  target_link_libraries(voiceinput PRIVATE ${TINYASR_LIBRARY} pthread dl m)
endif()

install(TARGETS voiceinput
  LIBRARY DESTINATION ${FCITX_INSTALL_ADDONDIR})

configure_file(voiceinput.conf.in voiceinput.conf @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/voiceinput.conf
  DESTINATION ${FCITX_INSTALL_PKGDATADIR}/addon)
