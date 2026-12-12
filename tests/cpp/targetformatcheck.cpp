#include "targetconfigparser.h"
#include <QCoreApplication>
#include <QFile>
#include <QTextStream>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly))
        return 2;
    QList<TargetDiagnostic> diagnostics;
    const bool valid = TargetConfigParser::parseBytes(input.readAll(), nullptr, diagnostics);
    QTextStream output(stderr);
    for (const auto& diagnostic : diagnostics)
        output << diagnostic.detail() << '\n';
    return valid ? 0 : 1;
}
