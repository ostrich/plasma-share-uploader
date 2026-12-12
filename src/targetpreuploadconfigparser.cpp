#include "targetpreuploadconfigparser.h"
#include "targetformat.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>

namespace {
const QRegularExpression kPlaceholderPattern(QStringLiteral(R"(\$\{([A-Z_]+)\})"));
constexpr int kDefaultPreUploadTimeoutMs = 30000;

using TargetFormat::appendDiagnostic;

}

bool TargetPreUploadConfigParser::parse(
    const QJsonObject& target, ParsedPreUploadConfig* parsed, QList<TargetDiagnostic>* diagnostics)
{
    const QJsonValue value = target.value(QStringLiteral("preUpload"));

    ParsedPreUploadConfig local;
    if (value.isUndefined()) {
        if (parsed) {
            *parsed = local;
        }
        return true;
    }

    if (!value.isArray()) {
        return appendDiagnostic(diagnostics, QStringLiteral("/preUpload"), QStringLiteral("preUpload.type"),
            QStringLiteral("Use an array of preprocessing rules."));
    }

    bool ok = true;
    const QJsonArray rules = value.toArray();
    for (int i = 0; i < rules.size(); ++i) {
        if (!rules.at(i).isObject()) {
            ok = appendDiagnostic(diagnostics, QStringLiteral("/preUpload/%1").arg(i),
                QStringLiteral("preUpload.rule.type"),
                QStringLiteral("Use an object for each rule."));
            continue;
        }

        ParsedPreUploadRule parsedRule;
        const QString ruleJsonPath = QStringLiteral("/preUpload/%1").arg(i);
        const QJsonObject rule = rules.at(i).toObject();

        const QJsonArray mimePatterns = rule.value(u"mime").toArray();
        if (mimePatterns.isEmpty()) {
            ok = appendDiagnostic(diagnostics, QStringLiteral("%1/mime").arg(ruleJsonPath),
                QStringLiteral("preUpload.mime.empty"),
                QStringLiteral("Must be a non-empty list."));
        } else {
            for (int mimeIndex = 0; mimeIndex < mimePatterns.size(); ++mimeIndex) {
                const QJsonValue patternValue = mimePatterns.at(mimeIndex);
                if (!patternValue.isString()) {
                    ok = appendDiagnostic(diagnostics, QStringLiteral("%1/mime/%2").arg(ruleJsonPath).arg(mimeIndex),
                        QStringLiteral("preUpload.mime.type"),
                        QStringLiteral("Must contain non-empty strings."));
                    continue;
                }
                const QString pattern = patternValue.toString();
                if (!TargetFormat::mimePattern(pattern))
                    ok = appendDiagnostic(diagnostics, QStringLiteral("%1/mime/%2").arg(ruleJsonPath).arg(mimeIndex),
                        QStringLiteral("preUpload.mime.invalid"), QStringLiteral("Use an exact MIME type, type/*, or */*"));
                if (!pattern.isEmpty()) {
                    parsedRule.mimePatterns.append(pattern.toLower());
                }
            }
        }

        const QString fileHandling = rule.value(u"fileHandling").toString();
        const bool validFileHandling
            = fileHandling == QLatin1StringView("inplace_copy") || fileHandling == QLatin1StringView("output_file");
        if (!validFileHandling) {
            ok = appendDiagnostic(diagnostics, QStringLiteral("%1/fileHandling").arg(ruleJsonPath),
                QStringLiteral("preUpload.fileHandling.invalid"),
                QStringLiteral("Must be inplace_copy or output_file."));
        } else {
            parsedRule.fileHandling = fileHandling == QLatin1StringView("output_file")
                ? PreUploadFileHandling::OutputFile
                : PreUploadFileHandling::InplaceCopy;
        }

        const QJsonArray commands = rule.value(u"commands").toArray();
        if (commands.isEmpty()) {
            ok = appendDiagnostic(diagnostics, QStringLiteral("%1/commands").arg(ruleJsonPath),
                QStringLiteral("preUpload.commands.empty"),
                QStringLiteral("Must be a non-empty list."));
        } else if (validFileHandling && fileHandling == QLatin1StringView("output_file") && commands.size() != 1) {
            ok = appendDiagnostic(diagnostics, QStringLiteral("%1/commands").arg(ruleJsonPath),
                QStringLiteral("preUpload.commands.output_file_count"),
                QStringLiteral("Must contain exactly one command for output_file."));
        }

        for (int commandIndex = 0; commandIndex < commands.size(); ++commandIndex) {
            if (!commands.at(commandIndex).isObject()) {
                ok = appendDiagnostic(diagnostics, QStringLiteral("%1/commands/%2").arg(ruleJsonPath).arg(commandIndex),
                    QStringLiteral("preUpload.command.type"),
                    QStringLiteral("Use an object for each command."));
                continue;
            }

            ParsedPreUploadCommand parsedCommand;
            const QString commandJsonPath = QStringLiteral("%1/commands/%2").arg(ruleJsonPath).arg(commandIndex);
            const QJsonArray argv = commands.at(commandIndex).toObject().value(u"argv").toArray();
            if (argv.isEmpty()) {
                ok = appendDiagnostic(diagnostics, QStringLiteral("%1/argv").arg(commandJsonPath),
                    QStringLiteral("preUpload.argv.empty"),
                    QStringLiteral("Must be a non-empty list."));
                continue;
            }

            bool hasFile = false;
            bool hasOutFile = false;
            for (int argIndex = 0; argIndex < argv.size(); ++argIndex) {
                if (!argv.at(argIndex).isString() || argv.at(argIndex).toString().isEmpty()) {
                    ok = appendDiagnostic(diagnostics, QStringLiteral("%1/argv/%2").arg(commandJsonPath).arg(argIndex),
                        QStringLiteral("preUpload.argv.entry.empty"),
                        QStringLiteral("Must contain non-empty strings."));
                    continue;
                }

                const QString arg = argv.at(argIndex).toString();
                parsedCommand.argv.append(arg);
                hasFile = hasFile || arg.contains(QStringLiteral("${FILE}"));
                hasOutFile = hasOutFile || arg.contains(QStringLiteral("${OUT_FILE}"));

                const auto matches = kPlaceholderPattern.globalMatch(arg);
                auto it = matches;
                while (it.hasNext()) {
                    const QString placeholder = it.next().captured(1);
                    if (placeholder != QLatin1StringView("FILE") && placeholder != QLatin1StringView("OUT_FILE")) {
                        ok = appendDiagnostic(diagnostics,
                            QStringLiteral("%1/argv/%2").arg(commandJsonPath).arg(argIndex),
                            QStringLiteral("preUpload.argv.placeholder.unsupported"),
                            QStringLiteral("Unsupported command placeholder ${%1}.")
                                .arg(placeholder));
                    }
                }
            }

            if (!hasFile) {
                ok = appendDiagnostic(diagnostics, QStringLiteral("%1/argv").arg(commandJsonPath),
                    QStringLiteral("preUpload.argv.file.missing"),
                    QStringLiteral("Must include ${FILE}."));
            }
            if (validFileHandling && fileHandling == QLatin1StringView("inplace_copy") && hasOutFile) {
                ok = appendDiagnostic(diagnostics, QStringLiteral("%1/argv").arg(commandJsonPath),
                    QStringLiteral("preUpload.argv.outfile.disallowed"),
                    QStringLiteral("Must not include ${OUT_FILE} for inplace_copy."));
            }

            if (commands.size() == 1 && fileHandling == u"output_file" && !hasOutFile)
                ok = appendDiagnostic(diagnostics, commandJsonPath + QStringLiteral("/argv"),
                    QStringLiteral("preUpload.argv.outfile.missing"),
                    QStringLiteral("Must include ${OUT_FILE} for output_file."));
            parsedRule.commands.append(parsedCommand);
        }

        const QJsonValue timeout = rule.value(QStringLiteral("timeoutMs"));
        if (!timeout.isUndefined()) {
            if (!timeout.isDouble() || timeout.toDouble() != timeout.toInt() || timeout.toInt() <= 0) {
                ok = appendDiagnostic(diagnostics, QStringLiteral("%1/timeoutMs").arg(ruleJsonPath),
                    QStringLiteral("preUpload.timeout.invalid"),
                    QStringLiteral("Must be a positive integer."));
            } else {
                parsedRule.timeoutMs = timeout.toInt(kDefaultPreUploadTimeoutMs);
            }
        }

        local.rules.append(parsedRule);
    }

    if (parsed) {
        *parsed = local;
    }
    return ok;
}
