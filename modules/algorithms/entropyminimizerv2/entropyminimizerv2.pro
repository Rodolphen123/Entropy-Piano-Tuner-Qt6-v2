include(../algorithms_func.pri)

$$declareAlgorithm(entropyminimizerv2, 2.0.0)

# additional files
SOURCES += auditorypreprocessing.cpp
SOURCES += entropyevaluator.cpp
SOURCES += entropyevaluatormanager.cpp
HEADERS += entropyevaluatormanager.h
HEADERS += auditorypreprocessing.h
HEADERS += entropyevaluator.h

msvc {
    # /fp:precise est indispensable pour :
    #   - l'immunitÃƒÆ’Ã‚Â© flottante du bucketing (round(Delta_k - phi)),
    #   - la reproductibilitÃƒÆ’Ã‚Â© des tests de dÃƒÆ’Ã‚Â©rive ÃƒÆ’Ã‚Â  1e-9,
    #   - le comportement dÃƒÆ’Ã‚Â©terministe de llround().
    # /fp:fast autorise des rÃƒÆ’Ã‚Â©associations qui casseraient tout ÃƒÆ’Ã‚Â§a.
    QMAKE_CXXFLAGS -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS_RELEASE -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS_DEBUG -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS += /fp:precise
    QMAKE_CXXFLAGS_RELEASE += /fp:precise
    QMAKE_CXXFLAGS_DEBUG += /fp:precise
}
