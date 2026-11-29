include(../algorithms_func.pri)

$$declareAlgorithm(entropyminimizerv2, 2.0.0)

# additional files
SOURCES += auditorypreprocessing.cpp
SOURCES += entropyevaluator.cpp
SOURCES += entropyevaluatormanager.cpp
HEADERS += entropyevaluatormanager.h
HEADERS += auditorypreprocessing.h
HEADERS += entropyevaluator.h
