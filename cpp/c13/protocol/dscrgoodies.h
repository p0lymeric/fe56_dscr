#pragma once

#include "protocol/dscrtypes.h"

#include <QColor>

struct DscrCallsign {
    static QColor calcCanonicalColour(qint64 callsign);
    static DscrSpecialMusic calcCanonicalLeitmotif(qint64 callsign);
};
