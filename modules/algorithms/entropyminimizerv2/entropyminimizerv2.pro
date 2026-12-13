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
    #   - l'immunitÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â© flottante du bucketing (round(Delta_k - phi)),
    #   - la reproductibilitÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â© des tests de dÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â©rive ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â  1e-9,
    #   - le comportement dÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â©terministe de llround().
    # /fp:fast autorise des rÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â©associations qui casseraient tout ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â§a.
    QMAKE_CXXFLAGS -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS_RELEASE -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS_DEBUG -= /fp:fast -fp:fast
    QMAKE_CXXFLAGS += /fp:precise
    QMAKE_CXXFLAGS_RELEASE += /fp:precise
    QMAKE_CXXFLAGS_DEBUG += /fp:precise
}
