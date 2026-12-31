include(../algorithms_func.pri)

$$declareAlgorithm(entropyminimizerv2, 2.0.0)

# additional files
SOURCES += auditorypreprocessing.cpp
SOURCES += entropyevaluator.cpp
SOURCES += entropyevaluatormanager.cpp
SOURCES += incrementalentropyaccumulator.cpp
HEADERS += entropyevaluatormanager.h
HEADERS += auditorypreprocessing.h
HEADERS += entropyevaluator.h
HEADERS += incrementalentropyaccumulator.h
HEADERS += curvaturetransitions.h

msvc {
    # /fp:precise est indispensable pour :
    #   - l'immunite flottante du bucketing (round(Delta_k - phi)),
    #   - la reproductibilite des tests de derive a 1e-9,
    #   - le comportement deterministe de llround().
    # /fp:fast autorise des reassociations qui casseraient tout ca.
    QMAKE_CXXFLAGS -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS_RELEASE -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS_DEBUG -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS += /fp:precise
    QMAKE_CXXFLAGS_RELEASE += /fp:precise
    QMAKE_CXXFLAGS_DEBUG += /fp:precise
}
