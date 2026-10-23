#pragma once

#include <QObject>
#include <QUrl>

// Open and save dialogs, behind an interface so tests can answer them.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    virtual void openSequence(const QUrl &folder) = 0;
    virtual void saveSequence(const QUrl &suggestedUrl) = 0;
    virtual void exportMap(const QUrl &suggestedUrl) = 0;

signals:
    void openSelected(const QUrl &url);
    void saveSelected(const QUrl &url);
    // format is "svg" or "png", from the filter the person picked, for a
    // name typed without a suffix.
    void exportSelected(const QUrl &url, const QString &format);
    void failed(const QString &message);
    void cancelled();
};
