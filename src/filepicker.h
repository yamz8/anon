#pragma once

#include <QObject>
#include <QUrl>

// Every file and folder choice anon asks for, behind one interface so tests
// can answer them without a desktop portal.
class FilePicker : public QObject {
    Q_OBJECT

public:
    enum Purpose {
        OpenDicomFile,
        OpenDicomFolder,
        ChooseOutputFolder,
        SaveAudit,
        OpenProfile,
        SaveProfile,
    };
    Q_ENUM(Purpose)

    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    // suggested is a folder or file to start in, when there is a good one.
    virtual void request(Purpose purpose, const QString &suggested = {}) = 0;

signals:
    void selected(int purpose, const QUrl &url);
    void failed(const QString &message);
};
