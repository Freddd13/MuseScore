set(PERFORMANCEEDITOR_SRC
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/scoremixstate.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/scoremixstate.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/audiocalibration.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/audiocalibration.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/instrumentprobe.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/instrumentprobe.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/vstpanel.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/vstpanel.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/sharedpiano.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/sharedpiano.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/vstparameters.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/vstparameters.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/vstpresets.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/vstpresets.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/systemlocks.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/systemlocks.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/engravingtools.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/engravingtools.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/engravingedit.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/engravinghandles.cpp
      ${CMAKE_CURRENT_LIST_DIR}/rollnotation.cpp
      ${CMAKE_CURRENT_LIST_DIR}/rollnotation.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/featuregate.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/featuregate.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/workspaceviews.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/workspaceviews.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/pianotouch.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/pianotouch.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/phrasevelocity.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/phrasevelocity.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/phraseeditor.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/studiobar.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/studiobar.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/editorareas.cpp
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/editorareas.h
      ${CMAKE_CURRENT_LIST_DIR}/../workflow/realtimematcher.h
      ${CMAKE_CURRENT_LIST_DIR}/controllerdeck.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performanceeditor.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performanceeditor.h
      ${CMAKE_CURRENT_LIST_DIR}/parameteredit.cpp
      ${CMAKE_CURRENT_LIST_DIR}/parameteredit.h
      ${CMAKE_CURRENT_LIST_DIR}/performanceview.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performanceview.h
      ${CMAKE_CURRENT_LIST_DIR}/performanceselection.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performanceselection.h
      ${CMAKE_CURRENT_LIST_DIR}/performancesettings.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performancesettings.h
      ${CMAKE_CURRENT_LIST_DIR}/performanceoverlay.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performancepainting.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performancelabels.h
      ${CMAKE_CURRENT_LIST_DIR}/expressioncompare.cpp
      ${CMAKE_CURRENT_LIST_DIR}/markvelocity.cpp
      ${CMAKE_CURRENT_LIST_DIR}/markvelocity.h
      ${CMAKE_CURRENT_LIST_DIR}/performancewheel.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performanceinteraction.cpp
      ${CMAKE_CURRENT_LIST_DIR}/selectiongestures.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performancecontrols.cpp
      ${CMAKE_CURRENT_LIST_DIR}/performanceux.cpp
      ${CMAKE_CURRENT_LIST_DIR}/editorstate.cpp
      ${CMAKE_CURRENT_LIST_DIR}/editorsettings.cpp
      ${CMAKE_CURRENT_LIST_DIR}/editorsettings.h
      ${CMAKE_CURRENT_LIST_DIR}/tempocurves.cpp
      ${CMAKE_CURRENT_LIST_DIR}/envelopepreview.cpp
      ${CMAKE_CURRENT_LIST_DIR}/workflowlanes.h
      ${CMAKE_CURRENT_LIST_DIR}/workflowlanes.cpp
      )

if(SCRIPT_INTERFACE)
 list(APPEND PERFORMANCEEDITOR_SRC ${CMAKE_CURRENT_LIST_DIR}/../workflow/engravingcandidate.cpp ${CMAKE_CURRENT_LIST_DIR}/../workflow/engravingcandidate.h)
 list(APPEND PERFORMANCEEDITOR_SRC ${CMAKE_CURRENT_LIST_DIR}/timingeditor.cpp ${CMAKE_CURRENT_LIST_DIR}/ornamentevents.cpp ${CMAKE_CURRENT_LIST_DIR}/timingeditor.h)
 list(APPEND PERFORMANCEEDITOR_SRC ${CMAKE_CURRENT_LIST_DIR}/miditrackpane.cpp ${CMAKE_CURRENT_LIST_DIR}/miditrackpane.h ${CMAKE_CURRENT_LIST_DIR}/miditrackinteraction.cpp ${CMAKE_CURRENT_LIST_DIR}/miditrackplayback.cpp ${CMAKE_CURRENT_LIST_DIR}/miditrackalignment.cpp)
 list(APPEND PERFORMANCEEDITOR_SRC ${CMAKE_CURRENT_LIST_DIR}/rollwriting.cpp ${CMAKE_CURRENT_LIST_DIR}/rollwritingmodel.cpp ${CMAKE_CURRENT_LIST_DIR}/rollwritinginteraction.cpp ${CMAKE_CURRENT_LIST_DIR}/rollwriting.h)
 list(APPEND PERFORMANCEEDITOR_SRC ${CMAKE_CURRENT_LIST_DIR}/spectrumchords.cpp ${CMAKE_CURRENT_LIST_DIR}/spectrumchords.h)
 list(APPEND PERFORMANCEEDITOR_SRC ${CMAKE_CURRENT_LIST_DIR}/spectrumscorepeek.cpp ${CMAKE_CURRENT_LIST_DIR}/spectrumscorepeek.h)
 list(APPEND PERFORMANCEEDITOR_SRC ${CMAKE_CURRENT_LIST_DIR}/spectrumpane.cpp ${CMAKE_CURRENT_LIST_DIR}/spectrumpane.h ${CMAKE_CURRENT_LIST_DIR}/spectrumoverview.h ${CMAKE_CURRENT_LIST_DIR}/studiosources.h ${CMAKE_CURRENT_LIST_DIR}/spectrumguides.cpp ${CMAKE_CURRENT_LIST_DIR}/spectrumdisplay.cpp ${CMAKE_CURRENT_LIST_DIR}/spectrumdisplay.h ${CMAKE_CURRENT_LIST_DIR}/spectrumlisten.cpp ${CMAKE_CURRENT_LIST_DIR}/spectrumlisten.h ${CMAKE_CURRENT_LIST_DIR}/spectrumbeat.cpp ${CMAKE_CURRENT_LIST_DIR}/spectrumbeat.h ${CMAKE_CURRENT_LIST_DIR}/spectrumannotation.cpp ${CMAKE_CURRENT_LIST_DIR}/spectrumannotation.h)
endif()
