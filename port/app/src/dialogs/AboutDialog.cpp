#include "dialogs/AboutDialog.h"

#include <QDialogButtonBox>
#include <QFont>
#include <QLabel>
#include <QVBoxLayout>

#include "version.h"

AboutDialog::AboutDialog(QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("aboutDialog"));
    setWindowTitle(tr("About TortoiseGit"));

    auto *layout = new QVBoxLayout(this);

    auto *title = new QLabel(tr("TortoiseGit"), this);
    title->setObjectName(QStringLiteral("titleLabel"));
    QFont titleFont = title->font();
    titleFont.setPointSize(titleFont.pointSize() + 8);
    titleFont.setBold(true);
    title->setFont(titleFont);
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);

    auto *versionLabel = new QLabel(tr("tortoisegit %1 - cross-platform port (phase 1)")
                                        .arg(QLatin1String(TORTOISEGIT_VERSION)), this);
    versionLabel->setObjectName(QStringLiteral("versionLabel"));
    versionLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(versionLabel);

    auto *qtLabel = new QLabel(tr("Running on Qt %1").arg(QString::fromLatin1(qVersion())), this);
    qtLabel->setObjectName(QStringLiteral("qtLabel"));
    qtLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(qtLabel);

    layout->addSpacing(12);

    auto *description = new QLabel(tr("A cross-platform port of TortoiseGit, the Windows\n"
                                       "shell extension for git version control.\n\n"
                                       "This application (tortoisegit) replaces TortoiseProc.exe on\n"
                                       "Linux and other platforms with the About, Commit, Log,\n"
                                       "Sync and Settings dialogs. All git access goes through\n"
                                       "the git command line, mirroring the original."),
                                    this);
    description->setAlignment(Qt::AlignCenter);
    layout->addWidget(description);

    auto *license = new QLabel(tr("License: GNU General Public License, version 2 (GPLv2)\n"
                                  "See the LICENSE file in the TortoiseGit repository."),
                               this);
    license->setAlignment(Qt::AlignCenter);
    layout->addWidget(license);

    auto *links = new QLabel(tr("Project: <a href=\"https://tortoisegit.org\">https://tortoisegit.org</a><br/>"
                                "Sources: <a href=\"https://github.com/tortoisegit/tortoisegit\">https://github.com/tortoisegit/tortoisegit</a>"),
                             this);
    links->setAlignment(Qt::AlignCenter);
    links->setOpenExternalLinks(true);
    layout->addWidget(links);

    layout->addSpacing(12);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
