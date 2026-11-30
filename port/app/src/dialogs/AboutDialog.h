#pragma once

#include <QDialog>

// About dialog: app name/version, TortoiseGit lineage, license and project URLs
// (mirrors the upstream AboutDlg).
class AboutDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AboutDialog(QWidget *parent = nullptr);
};
