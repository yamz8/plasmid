#pragma once

#include <QObject>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "enzymes.h"
#include "maplayout.h"
#include "plasmid.h"

class FilePicker;

// The open plasmid and everything the window does to it: selection, view,
// restriction sites, search, edits with undo, saving and exporting.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasSequence READ hasSequence NOTIFY documentChanged)
    Q_PROPERTY(QString name READ name NOTIFY documentChanged)
    Q_PROPERTY(int length READ length NOTIFY documentChanged)
    Q_PROPERTY(bool circular READ circular WRITE setCircular NOTIFY documentChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY documentChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY historyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QVariantList features READ features NOTIFY featuresChanged)
    Q_PROPERTY(int selected READ selected WRITE select NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(bool linear READ linear WRITE setLinear NOTIFY viewChanged)
    Q_PROPERTY(double rotation READ rotation WRITE setRotation NOTIFY viewChanged)
    Q_PROPERTY(QVariantList enzymes READ enzymes NOTIFY sitesChanged)
    Q_PROPERTY(bool singleCuttersOnly READ singleCuttersOnly WRITE setSingleCuttersOnly NOTIFY sitesChanged)
    Q_PROPERTY(int siteCount READ siteCount NOTIFY sitesChanged)
    Q_PROPERTY(int cursor READ cursor WRITE setCursor NOTIFY cursorChanged)
    Q_PROPERTY(QString motif READ motif NOTIFY searchChanged)
    Q_PROPERTY(int hitCount READ hitCount NOTIFY searchChanged)
    Q_PROPERTY(int currentHit READ currentHit NOTIFY searchChanged)
    Q_PROPERTY(QStringList featureTypes READ featureTypes CONSTANT)
    Q_PROPERTY(QVariantList recentFiles READ recentFiles NOTIFY recentFilesChanged)

public:
    explicit Backend(FilePicker *picker = nullptr, QObject *parent = nullptr);

    bool hasSequence() const { return m_plasmid.length() > 0; }
    QString name() const { return m_plasmid.name; }
    int length() const { return m_plasmid.length(); }
    bool circular() const { return m_plasmid.circular; }
    QString fileName() const;
    bool dirty() const { return m_state != m_savedState; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString error() const { return m_error; }
    QString status() const { return m_status; }
    QVariantList features() const;
    int selected() const { return m_selected; }
    QVariantMap selection() const;
    bool linear() const { return m_linear || !m_plasmid.circular; }
    double rotation() const { return m_rotation; }
    QVariantList enzymes() const;
    bool singleCuttersOnly() const { return m_singleCuttersOnly; }
    int siteCount() const { return m_sites.size(); }
    int cursor() const { return m_cursor; }
    QString motif() const { return m_motif; }
    int hitCount() const { return m_hits.size(); }
    int currentHit() const { return m_currentHit; }
    QStringList featureTypes() const;
    QVariantList recentFiles() const;
    // Where recently opened files are remembered; none are kept until set.
    void setRecentPath(const QString &path);

    const Plasmid &plasmid() const { return m_plasmid; }
    const QList<Match> &hits() const { return m_hits; }
    QList<MapSite> sites() const { return m_sites; }
    MapOptions mapOptions() const;
    QString savePath() const { return m_savePath; }

    Q_INVOKABLE bool openFile(const QString &pathOrUrl);
    Q_INVOKABLE void openDialog();
    // Opens pUC19, bundled in the binary, so there is a map to try.
    Q_INVOKABLE bool openExample();
    Q_INVOKABLE bool openRecent(int index);
    // Saves to the file chosen with Save As; until there is one, asks.
    Q_INVOKABLE void save();
    Q_INVOKABLE void saveAs();
    Q_INVOKABLE bool saveTo(const QString &pathOrUrl);
    Q_INVOKABLE void exportDialog();
    Q_INVOKABLE bool exportTo(const QString &pathOrUrl);

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void selectStep(int delta);
    Q_INVOKABLE void setLinear(bool linear);
    // The molecule's topology, not the view. Saving writes it into LOCUS.
    Q_INVOKABLE void setCircular(bool circular);
    Q_INVOKABLE void setRotation(double degrees);
    Q_INVOKABLE void rotate(double degrees) { setRotation(m_rotation + degrees); }
    Q_INVOKABLE void setCursor(int position);
    Q_INVOKABLE void moveCursor(int delta);

    Q_INVOKABLE int search(const QString &motif);
    Q_INVOKABLE void nextHit(int direction);
    Q_INVOKABLE void clearSearch();

    Q_INVOKABLE void setEnzymeEnabled(const QString &name, bool enabled);
    Q_INVOKABLE void setAllEnzymesEnabled(bool enabled);
    Q_INVOKABLE void setSingleCuttersOnly(bool single);

    // Feature maps carry label, type, start and end (1-based), strand
    // (1, -1, 0) and color; a start past the end wraps across the origin.
    Q_INVOKABLE int addFeature(const QVariantMap &values);
    Q_INVOKABLE bool updateFeature(int index, const QVariantMap &values);
    Q_INVOKABLE void removeFeature(int index);
    // A feature's label, type and length in a line, for the map's tooltip.
    Q_INVOKABLE QString featureSummary(int index) const;
    Q_INVOKABLE QString defaultColor(const QString &type) const { return Feature::defaultColor(type).name(); }
    Q_INVOKABLE void clearError();
    // Notices and the map's "bp" are translated again when the language changes.
    void retranslate();

signals:
    void documentChanged();
    void historyChanged();
    void errorChanged();
    void statusChanged();
    void featuresChanged();
    void selectionChanged();
    void viewChanged();
    void sitesChanged();
    void cursorChanged();
    void searchChanged();
    // A save or export dialog was closed without choosing a file.
    void dialogCancelled();
    // Anything that changes what the map draws.
    void mapChanged();
    void recentFilesChanged();

private:
    struct Snapshot {
        QList<Feature> features;
        bool circular = true;
        int selected;
        int state;
    };

    struct Phrase {
        const char *source = nullptr;
        QStringList args;
        int n = -1;
        QString literal;
    };

    void load(const Plasmid &plasmid, const QString &path);
    bool openPath(const QString &path, const QString &shownName);
    // Where save and export dialogs start: beside the file, or in Documents.
    QString documentFolder() const;
    QStringList readRecent() const;
    void remember(const QString &path);
    void commit();
    void restore(const Snapshot &snapshot);
    void findSites();
    void recomputeSites();
    void setError(const QString &message);
    void setStatus(const QString &message);
    void setErrorPhrase(const Phrase &phrase);
    void setStatusPhrase(const Phrase &phrase);
    Phrase notice(const char *source, const QStringList &args = {}, int n = -1) const;
    QString phraseText(const Phrase &phrase) const;
    QString problemText(const Problem &problem) const;
    QString translatedFragment(const QString &english) const;
    void showWarnings(const QList<Problem> &warnings);
    void refreshOpenError();
    bool applyValues(Feature *feature, const QVariantMap &values, QString *error) const;
    QVariantMap featureMap(int index) const;

    FilePicker *m_picker = nullptr;
    Plasmid m_plasmid;
    QString m_sourcePath, m_savePath, m_recentPath;
    QList<Snapshot> m_undo, m_redo;
    int m_state = 0, m_savedState = 0, m_nextState = 1;
    QString m_error, m_status;
    Phrase m_errorPhrase, m_statusPhrase;
    QList<Problem> m_warnings;
    bool m_showingWarnings = false;
    QList<Problem> m_openProblems;
    QString m_openName;
    bool m_openFailed = false;
    int m_selected = -1;
    bool m_linear = false;
    double m_rotation = 0;
    QSet<QString> m_disabledEnzymes;
    bool m_singleCuttersOnly = true;
    QList<MapSite> m_sites;
    QHash<QString, int> m_cutCounts;
    // Every enzyme's cuts, found once per sequence; the map shows a filtered few.
    QHash<QString, QList<Cut>> m_cuts;
    int m_cursor = 0;
    // The map marks the cursor only once it has been moved or set.
    bool m_cursorPlaced = false;
    QString m_motif;
    QList<Match> m_hits;
    int m_currentHit = -1;
};
