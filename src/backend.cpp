#include "backend.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

#include "enzymes.h"
#include "filepicker.h"

namespace {
QString localPath(const QString &pathOrUrl) {
    const QUrl url(pathOrUrl);
    return url.isLocalFile() ? url.toLocalFile() : pathOrUrl;
}

constexpr int RecentCount = 9;
const QString ExamplePath = QStringLiteral(":/examples/pUC19.gb");
} // namespace

Backend::Backend(FilePicker *picker, QObject *parent) : QObject(parent), m_picker(picker) {
    if (m_picker) {
        connect(m_picker, &FilePicker::openSelected, this, [this](const QUrl &url) { openFile(url.toString()); });
        connect(m_picker, &FilePicker::saveSelected, this, [this](const QUrl &url) { saveTo(url.toString()); });
        connect(m_picker, &FilePicker::exportSelected, this, [this](const QUrl &url, const QString &format) {
            QString path = url.toLocalFile();
            const QString suffix = QFileInfo(path).suffix().toLower();
            if (suffix != "svg" && suffix != "png")
                path += "." + format;
            exportTo(path);
        });
        connect(m_picker, &FilePicker::failed, this, &Backend::setError);
        connect(m_picker, &FilePicker::cancelled, this, &Backend::dialogCancelled);
    }
}

QString Backend::fileName() const {
    const QString path = m_savePath.isEmpty() ? m_sourcePath : m_savePath;
    return path.isEmpty() ? QString() : QFileInfo(path).fileName();
}

QString Backend::documentFolder() const {
    const QString path = m_savePath.isEmpty() ? m_sourcePath : m_savePath;
    if (!path.isEmpty())
        return QFileInfo(path).absolutePath();
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(documents).exists() ? documents : QDir::homePath();
}

void Backend::setRecentPath(const QString &path) {
    m_recentPath = path;
    emit recentFilesChanged();
}

QStringList Backend::readRecent() const {
    QFile file(m_recentPath);
    if (m_recentPath.isEmpty() || !file.open(QIODevice::ReadOnly))
        return {};
    QStringList paths;
    for (const QString &line : QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts))
        if (QFileInfo::exists(line) && !paths.contains(line))
            paths << line;
    return paths.mid(0, RecentCount);
}

void Backend::remember(const QString &path) {
    if (m_recentPath.isEmpty())
        return;
    QStringList paths = readRecent();
    paths.removeAll(path);
    paths.prepend(path);
    QDir().mkpath(QFileInfo(m_recentPath).absolutePath());
    QSaveFile file(m_recentPath);
    file.setDirectWriteFallback(false);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(paths.mid(0, RecentCount).join('\n').toUtf8() + '\n');
        file.commit();
    }
    emit recentFilesChanged();
}

QVariantList Backend::recentFiles() const {
    QVariantList list;
    const QString home = QDir::homePath();
    for (const QString &path : readRecent()) {
        QString folder = QFileInfo(path).absolutePath();
        if (folder == home || folder.startsWith(home + "/"))
            folder = "~" + folder.mid(home.size());
        list << QVariantMap{{"path", path}, {"name", QFileInfo(path).fileName()}, {"folder", folder}};
    }
    return list;
}

QStringList Backend::featureTypes() const {
    return {"CDS", "gene", "promoter", "terminator", "rep_origin", "primer_bind", "protein_bind", "RBS",
            "misc_feature"};
}

QVariantMap Backend::featureMap(int index) const {
    const Feature &feature = m_plasmid.features[index];
    QVariantList qualifiers;
    for (const auto &q : feature.qualifiers) {
        // Colors are shown as the swatch, not as text.
        if (q.key.startsWith("ApEinfo_"))
            continue;
        qualifiers << QVariantMap{{"key", q.key}, {"value", q.flag ? QString() : q.value}};
    }
    return {{"index", index},
            {"type", feature.type},
            {"label", feature.label()},
            {"start", feature.start()},
            {"end", feature.end()},
            {"strand", feature.strand},
            {"length", feature.length()},
            {"color", feature.color().name()},
            {"location", formatLocation(feature)},
            {"qualifiers", qualifiers}};
}

QString Backend::featureSummary(int index) const {
    if (index < 0 || index >= m_plasmid.features.size())
        return {};
    const Feature &feature = m_plasmid.features[index];
    const QString size = tr("%1 bp").arg(QLocale().toString(feature.length()));
    return feature.label() == feature.type ? QStringLiteral("%1 · %2").arg(feature.type, size)
                                           : QStringLiteral("%1 · %2 · %3").arg(feature.label(), feature.type, size);
}

QVariantList Backend::features() const {
    QVariantList list;
    for (int i = 0; i < m_plasmid.features.size(); ++i)
        list << featureMap(i);
    return list;
}

QVariantMap Backend::selection() const {
    return m_selected >= 0 && m_selected < m_plasmid.features.size() ? featureMap(m_selected) : QVariantMap();
}

QVariantList Backend::enzymes() const {
    // Enzymes that cut come first, single cutters at the top, so the useful
    // ones are not buried under the many that never cut this sequence.
    QList<const Enzyme *> order;
    for (const auto &enzyme : commonEnzymes())
        order << &enzyme;
    auto rank = [this](const Enzyme *enzyme) {
        const int count = m_cutCounts.value(enzyme->name);
        return count == 1 ? 0 : count > 1 ? 1 : 2;
    };
    std::stable_sort(order.begin(), order.end(), [&](const Enzyme *a, const Enzyme *b) { return rank(a) < rank(b); });
    const QStringList groups = {tr("Cut once"), tr("Cut more than once"), tr("Don't cut")};
    QVariantList list;
    for (const Enzyme *enzyme : order)
        list << QVariantMap{{"name", enzyme->name},
                            {"site", QString::fromLatin1(enzyme->site)},
                            {"enabled", !m_disabledEnzymes.contains(enzyme->name)},
                            {"count", m_cutCounts.value(enzyme->name)},
                            {"group", groups[rank(enzyme)]}};
    return list;
}

MapOptions Backend::mapOptions() const {
    MapOptions options;
    options.linear = linear();
    options.rotation = m_rotation;
    options.sites = m_sites;
    options.selected = m_selected;
    options.cursor = m_cursorPlaced ? m_cursor : -1;
    options.hits = m_hits;
    return options;
}

Backend::Phrase Backend::notice(const char *source, const QStringList &args, int n) const {
    Phrase result;
    result.source = source;
    result.args = args;
    result.n = n;
    return result;
}

QString Backend::phraseText(const Phrase &phrase) const {
    if (!phrase.source)
        return phrase.literal;
    QString text = phrase.n < 0 ? tr(phrase.source) : tr(phrase.source, nullptr, phrase.n);
    for (const QString &arg : phrase.args)
        text = text.arg(arg);
    return text;
}

QString Backend::problemText(const Problem &problem) const {
    if (!problem.source)
        return problem.message;
    QString text = tr(problem.source);
    for (const QString &arg : problem.args)
        text = text.arg(translatedFragment(arg));
    return text;
}

QString Backend::translatedFragment(const QString &english) const {
    // Location errors are arguments of "Left out a %1: %2". Translate the
    // ones with a stable shape; anything else stays as the parser wrote it.
    static const QRegularExpression outside("^Position (\\d+) is outside the (\\d+) bp sequence$");
    static const QRegularExpression backwards("^Range (\\d+)\\.\\.(\\d+) runs backwards on a linear sequence$");
    static const QRegularExpression otherRecord("^Locations in other records are not supported: (.*)$");
    static const QRegularExpression cannotRead("^Cannot read the location \"(.*)\"$");
    if (const auto match = outside.match(english); match.hasMatch())
        return tr("Position %1 is outside the %2 bp sequence").arg(match.captured(1), match.captured(2));
    if (const auto match = backwards.match(english); match.hasMatch())
        return tr("Range %1..%2 runs backwards on a linear sequence").arg(match.captured(1), match.captured(2));
    if (const auto match = otherRecord.match(english); match.hasMatch())
        return tr("Locations in other records are not supported: %1").arg(match.captured(1));
    if (const auto match = cannotRead.match(english); match.hasMatch())
        return tr("Cannot read the location \"%1\"").arg(match.captured(1));
    if (english == QLatin1String("Mixed strands in one location are not supported"))
        return tr("Mixed strands in one location are not supported");
    if (english == QLatin1String("it has no location"))
        return tr("it has no location");
    return english;
}

void Backend::setErrorPhrase(const Phrase &phrase) {
    m_errorPhrase = phrase;
    const QString message = phraseText(phrase);
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

void Backend::setStatusPhrase(const Phrase &phrase) {
    m_showingWarnings = false;
    m_statusPhrase = phrase;
    setStatus(phraseText(phrase));
}

void Backend::showWarnings(const QList<Problem> &warnings) {
    m_warnings = warnings;
    m_showingWarnings = !warnings.isEmpty();
    m_statusPhrase = {};
    if (warnings.isEmpty()) {
        setStatus({});
        return;
    }
    QStringList texts;
    for (const Problem &problem : warnings)
        texts << (problem.line > 0 ? tr("line %1: %2").arg(problem.line).arg(problemText(problem)) : problemText(problem));
    if (texts.size() > 2)
        texts = texts.mid(0, 1) << tr("and %n more", "", int(texts.size()) - 1);
    setStatus(texts.join("; "));
}

void Backend::refreshOpenError() {
    QStringList texts;
    for (const Problem &problem : m_openProblems)
        if (problem.error)
            texts << (problem.line > 0 ? tr("line %1: %2").arg(problem.line).arg(problemText(problem))
                                       : problemText(problem));
    setErrorPhrase(notice("Could not open %1: %2", {m_openName, texts.join("; ")}));
}

void Backend::retranslate() {
    if (m_openFailed)
        refreshOpenError();
    else if (m_errorPhrase.source || !m_errorPhrase.literal.isEmpty()) {
        const QString message = phraseText(m_errorPhrase);
        if (m_error != message) {
            m_error = message;
            emit errorChanged();
        }
    }
    if (m_showingWarnings)
        showWarnings(m_warnings);
    else if (m_statusPhrase.source || !m_statusPhrase.literal.isEmpty())
        setStatus(phraseText(m_statusPhrase));
    emit sitesChanged();
    emit mapChanged();
}

void Backend::setError(const QString &message) {
    // A string already translated, such as a validation error. Kept as a
    // literal so a later language change does not restore an older notice.
    m_errorPhrase = {};
    m_errorPhrase.literal = message;
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

void Backend::clearError() {
    setError({});
}

void Backend::setStatus(const QString &message) {
    m_status = message;
    emit statusChanged();
}

bool Backend::openFile(const QString &pathOrUrl) {
    const QString path = QFileInfo(localPath(pathOrUrl)).absoluteFilePath();
    if (!openPath(path, QFileInfo(path).fileName()))
        return false;
    remember(path);
    return true;
}

bool Backend::openExample() {
    return openPath(ExamplePath, QStringLiteral("pUC19.gb"));
}

bool Backend::openRecent(int index) {
    const QStringList paths = readRecent();
    return index >= 0 && index < paths.size() && openFile(paths[index]);
}

bool Backend::openPath(const QString &path, const QString &shownName) {
    const ParseResult result = loadSequenceFile(path);
    if (!result.ok()) {
        m_openFailed = true;
        m_openName = shownName;
        m_openProblems = result.problems;
        m_showingWarnings = false;
        m_statusPhrase = {};
        setStatus({});
        refreshOpenError();
        return false;
    }
    m_openFailed = false;
    load(result.plasmid, path);
    setErrorPhrase({});
    // A record with many odd features would fill the status line.
    QList<Problem> shown;
    for (const Problem &problem : result.problems)
        if (!problem.error)
            shown << problem;
    showWarnings(shown);
    return true;
}

void Backend::load(const Plasmid &plasmid, const QString &path) {
    m_plasmid = plasmid;
    // The bundled example has no folder of its own to save beside.
    m_sourcePath = path.startsWith(':') ? QString() : QFileInfo(path).absoluteFilePath();
    m_savePath.clear();
    m_undo.clear();
    m_redo.clear();
    m_state = m_savedState = m_nextState++;
    m_selected = -1;
    m_rotation = 0;
    m_linear = false;
    m_cursor = 0;
    m_cursorPlaced = false;
    m_motif.clear();
    m_hits.clear();
    m_currentHit = -1;
    findSites();
    recomputeSites();
    emit documentChanged();
    emit historyChanged();
    emit featuresChanged();
    emit selectionChanged();
    emit viewChanged();
    emit cursorChanged();
    emit searchChanged();
    emit sitesChanged();
    emit mapChanged();
}

void Backend::openDialog() {
    if (m_picker)
        m_picker->openSequence(QUrl::fromLocalFile(documentFolder()));
}

void Backend::save() {
    if (!hasSequence())
        return;
    if (m_savePath.isEmpty())
        saveAs();
    else
        saveTo(m_savePath);
}

void Backend::saveAs() {
    if (!hasSequence() || !m_picker)
        return;
    // The first save suggests a new name beside the source, so the original
    // is replaced only when the person picks it on purpose.
    const QFileInfo source(m_savePath.isEmpty() ? m_sourcePath : m_savePath);
    const QString base = source.completeBaseName().isEmpty() ? m_plasmid.name : source.completeBaseName();
    const QString suggested = m_savePath.isEmpty() && m_plasmid.format == "genbank" ? base + "-edited.gb"
                                                                                     : base + ".gb";
    m_picker->saveSequence(QUrl::fromLocalFile(QDir(documentFolder()).filePath(suggested)));
}

bool Backend::saveTo(const QString &pathOrUrl) {
    const QString path = QFileInfo(localPath(pathOrUrl)).absoluteFilePath();
    QString error;
    Plasmid saved = m_plasmid;
    saved.format = "genbank";
    if (!saveGenBank(saved, path, &error)) {
        setErrorPhrase(notice("Could not save %1: %2", {QFileInfo(path).fileName(), error}));
        return false;
    }
    m_plasmid.format = "genbank";
    m_savePath = path;
    m_savedState = m_state;
    remember(path);
    setErrorPhrase({});
    setStatusPhrase(notice("Saved %1", {QFileInfo(path).fileName()}));
    emit documentChanged();
    emit historyChanged();
    return true;
}

void Backend::exportDialog() {
    if (!hasSequence() || !m_picker)
        return;
    const QFileInfo source(m_savePath.isEmpty() ? m_sourcePath : m_savePath);
    const QString base = source.completeBaseName().isEmpty() ? m_plasmid.name : source.completeBaseName();
    m_picker->exportMap(QUrl::fromLocalFile(QDir(documentFolder()).filePath(base + ".svg")));
}

bool Backend::exportTo(const QString &pathOrUrl) {
    const QString path = localPath(pathOrUrl);
    QString error;
    if (!exportMap(m_plasmid, mapOptions(), path, 3000, &error)) {
        setErrorPhrase(notice("Could not export %1: %2", {QFileInfo(path).fileName(), error}));
        return false;
    }
    setErrorPhrase({});
    setStatusPhrase(notice("Exported %1", {QFileInfo(path).fileName()}));
    return true;
}

void Backend::commit() {
    m_undo << Snapshot{m_plasmid.features, m_plasmid.circular, m_selected, m_state};
    m_redo.clear();
    m_state = m_nextState++;
}

void Backend::restore(const Snapshot &snapshot) {
    const bool topology = m_plasmid.circular != snapshot.circular;
    m_plasmid.features = snapshot.features;
    m_plasmid.circular = snapshot.circular;
    m_selected = snapshot.selected < m_plasmid.features.size() ? snapshot.selected : -1;
    m_state = snapshot.state;
    if (topology) {
        findSites();
        recomputeSites();
        emit documentChanged();
        emit sitesChanged();
        emit viewChanged();
    }
    emit featuresChanged();
    emit selectionChanged();
    emit historyChanged();
    emit mapChanged();
}

void Backend::undo() {
    if (m_undo.isEmpty())
        return;
    m_redo << Snapshot{m_plasmid.features, m_plasmid.circular, m_selected, m_state};
    restore(m_undo.takeLast());
}

void Backend::redo() {
    if (m_redo.isEmpty())
        return;
    m_undo << Snapshot{m_plasmid.features, m_plasmid.circular, m_selected, m_state};
    restore(m_redo.takeLast());
}

void Backend::select(int index) {
    if (index < -1 || index >= m_plasmid.features.size())
        index = -1;
    if (index == m_selected)
        return;
    m_selected = index;
    if (index >= 0)
        setCursor(m_plasmid.features[index].start() - 1);
    emit selectionChanged();
    emit mapChanged();
}

void Backend::selectStep(int delta) {
    // Steps through features in the order they sit on the sequence.
    QList<int> order;
    const QList<bool> shown = shownFeatures(m_plasmid);
    for (int i = 0; i < m_plasmid.features.size(); ++i)
        if (shown[i])
            order << i;
    if (order.isEmpty())
        return;
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
        return m_plasmid.features[a].start() < m_plasmid.features[b].start();
    });
    const int at = order.indexOf(m_selected);
    const int next = at < 0 ? (delta > 0 ? 0 : order.size() - 1) : (at + delta + order.size()) % order.size();
    select(order[next]);
}

void Backend::setCircular(bool circular) {
    if (!hasSequence() || m_plasmid.circular == circular)
        return;
    commit();
    m_plasmid.circular = circular;
    findSites();
    recomputeSites();
    setStatusPhrase(notice(circular ? "Read as circular" : "Read as linear"));
    emit documentChanged();
    emit historyChanged();
    emit viewChanged();
    emit sitesChanged();
    emit mapChanged();
}

void Backend::setLinear(bool value) {
    if (m_linear == value)
        return;
    m_linear = value;
    emit viewChanged();
    emit mapChanged();
}

void Backend::setRotation(double degrees) {
    degrees = std::fmod(std::fmod(degrees, 360.0) + 360.0, 360.0);
    if (qFuzzyCompare(m_rotation + 1, degrees + 1))
        return;
    m_rotation = degrees;
    emit viewChanged();
    emit mapChanged();
}

void Backend::setCursor(int position) {
    if (!hasSequence())
        return;
    position = m_plasmid.circular ? ((position % length()) + length()) % length() : qBound(0, position, length() - 1);
    if (position == m_cursor && m_cursorPlaced)
        return;
    m_cursor = position;
    m_cursorPlaced = true;
    emit cursorChanged();
    emit mapChanged();
}

void Backend::moveCursor(int delta) {
    setCursor(m_cursor + delta);
}

int Backend::search(const QString &text) {
    QString motif = text.toUpper();
    motif.remove(QRegularExpression("[\\s0-9-]"));
    m_motif = motif;
    m_hits.clear();
    m_currentHit = -1;
    const bool valid = isValidMotif(motif.toLatin1());
    if (motif.isEmpty() || valid)
        setStatusPhrase({});
    else
        setStatusPhrase(notice("A motif is made of bases and IUPAC codes (ACGT, N, R, Y, ...)"));
    if (valid) {
        m_hits = findMotif(m_plasmid.sequence, motif.toLatin1(), m_plasmid.circular);
        std::stable_sort(m_hits.begin(), m_hits.end(), [](const Match &a, const Match &b) { return a.start < b.start; });
        // The first hit at or after the cursor, so searching looks forward.
        for (int i = 0; i < m_hits.size() && m_currentHit < 0; ++i)
            if (m_hits[i].start >= m_cursor)
                m_currentHit = i;
        if (m_currentHit < 0 && !m_hits.isEmpty())
            m_currentHit = 0;
        if (m_currentHit >= 0)
            setCursor(m_hits[m_currentHit].start);
    }
    emit searchChanged();
    emit mapChanged();
    return m_hits.size();
}

void Backend::nextHit(int direction) {
    if (m_hits.isEmpty())
        return;
    m_currentHit = (m_currentHit + (direction < 0 ? -1 : 1) + m_hits.size()) % m_hits.size();
    setCursor(m_hits[m_currentHit].start);
    emit searchChanged();
    emit mapChanged();
}

void Backend::clearSearch() {
    m_motif.clear();
    m_hits.clear();
    m_currentHit = -1;
    emit searchChanged();
    emit mapChanged();
}

void Backend::findSites() {
    m_cuts.clear();
    m_cutCounts.clear();
    for (const auto &enzyme : commonEnzymes()) {
        const QList<Cut> cuts = hasSequence() ? findCuts(m_plasmid.sequence, m_plasmid.circular, enzyme) : QList<Cut>();
        m_cuts.insert(enzyme.name, cuts);
        m_cutCounts.insert(enzyme.name, cuts.size());
    }
}

void Backend::recomputeSites() {
    m_sites.clear();
    for (const auto &enzyme : commonEnzymes()) {
        const QList<Cut> cuts = m_cuts.value(enzyme.name);
        if (m_disabledEnzymes.contains(enzyme.name) || (m_singleCuttersOnly && cuts.size() != 1))
            continue;
        for (const auto &cut : cuts)
            m_sites << MapSite{enzyme.name, cut.position};
    }
    std::stable_sort(m_sites.begin(), m_sites.end(), [](const MapSite &a, const MapSite &b) { return a.position < b.position; });
}

void Backend::setEnzymeEnabled(const QString &name, bool enabled) {
    if (enabled == !m_disabledEnzymes.contains(name))
        return;
    if (enabled)
        m_disabledEnzymes.remove(name);
    else
        m_disabledEnzymes.insert(name);
    recomputeSites();
    emit sitesChanged();
    emit mapChanged();
}

void Backend::setAllEnzymesEnabled(bool enabled) {
    m_disabledEnzymes.clear();
    if (!enabled)
        for (const auto &enzyme : commonEnzymes())
            m_disabledEnzymes.insert(enzyme.name);
    recomputeSites();
    emit sitesChanged();
    emit mapChanged();
}

void Backend::setSingleCuttersOnly(bool single) {
    if (m_singleCuttersOnly == single)
        return;
    m_singleCuttersOnly = single;
    recomputeSites();
    emit sitesChanged();
    emit mapChanged();
}

bool Backend::applyValues(Feature *feature, const QVariantMap &values, QString *error) const {
    if (values.contains("type")) {
        const QString type = values.value("type").toString().trimmed();
        if (type.isEmpty() || type.contains(' ')) {
            *error = tr("A feature type is one word, such as CDS or promoter");
            return false;
        }
        feature->type = type;
    }
    if (values.contains("strand"))
        feature->strand = qBound(-1, values.value("strand").toInt(), 1);
    if (values.contains("start") || values.contains("end")) {
        const int start = values.value("start", feature->start()).toInt();
        const int end = values.value("end", feature->end()).toInt();
        // Unchanged positions keep a join's parts as they were.
        if (feature->ranges.isEmpty() || start != feature->start() || end != feature->end()) {
            if (start < 1 || end < 1 || start > length() || end > length()) {
                *error = tr("Positions run from 1 to %1").arg(length());
                return false;
            }
            if (start <= end)
                feature->ranges = {Range{start - 1, end}};
            else if (m_plasmid.circular)
                feature->ranges = {Range{start - 1, length()}, Range{0, end}};
            else {
                *error = tr("On a linear sequence the start comes before the end");
                return false;
            }
            // The file's location text no longer describes this feature.
            feature->sourceLocation.clear();
        }
    }
    if (values.contains("label"))
        feature->setLabel(values.value("label").toString().trimmed());
    if (values.contains("color")) {
        const QColor color(values.value("color").toString());
        if (color.isValid() && color != feature->color())
            feature->setColor(color);
    }
    return true;
}

int Backend::addFeature(const QVariantMap &values) {
    if (!hasSequence())
        return -1;
    Feature feature;
    feature.type = "misc_feature";
    QString error;
    if (!applyValues(&feature, values, &error)) {
        setError(error);
        return -1;
    }
    commit();
    m_plasmid.features << feature;
    m_selected = m_plasmid.features.size() - 1;
    setError({});
    emit featuresChanged();
    emit selectionChanged();
    emit historyChanged();
    emit mapChanged();
    return m_selected;
}

bool Backend::updateFeature(int index, const QVariantMap &values) {
    if (index < 0 || index >= m_plasmid.features.size())
        return false;
    Feature feature = m_plasmid.features[index];
    QString error;
    if (!applyValues(&feature, values, &error)) {
        setError(error);
        return false;
    }
    setError({});
    if (feature == m_plasmid.features[index])
        return true;
    commit();
    m_plasmid.features[index] = feature;
    emit featuresChanged();
    emit selectionChanged();
    emit historyChanged();
    emit mapChanged();
    return true;
}

void Backend::removeFeature(int index) {
    if (index < 0 || index >= m_plasmid.features.size())
        return;
    commit();
    m_plasmid.features.removeAt(index);
    m_selected = -1;
    emit featuresChanged();
    emit selectionChanged();
    emit historyChanged();
    emit mapChanged();
}
