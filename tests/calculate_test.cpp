#define main astro_targets_main
#include "../sky_planner_qt6.cpp"
#undef main

#include <QTemporaryDir>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    QSettings testSettings(dir.filePath("settings.ini"), QSettings::IniFormat);
    settings = &testSettings;
    put("object", "Moon");

    App window;
    bool dialogShown = false;
    auto dismissDialog = [&dialogShown] {
        QTimer::singleShot(0, [&dialogShown] {
            if (auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                dialogShown = true;
                dialog->accept();
            }
        });
    };

    dismissDialog();
    app.processEvents();
    if (dialogShown || P.name != "Moon" || P.body != 0 || window.rows.size() != 12 || !ready) {
        fprintf(stderr, "Valid startup calculation failed\n");
        return 1;
    }

    dialogShown = false;
    window.object->setEditText("Jupiter");
    dismissDialog();
    window.calculate();
    app.processEvents();
    if (dialogShown || P.name != "Jupiter" || P.body != 4 || window.rows.size() != 12) {
        fprintf(stderr, "Changing the object failed\n");
        return 1;
    }

    window.object->setEditText("   ");
    dismissDialog();
    window.calculate();
    if (!dialogShown || P.name != "Jupiter") {
        fprintf(stderr, "Empty object was not rejected\n");
        return 1;
    }

    dialogShown = false;
    window.object->setEditText("Moon");
    window.lat->setText("91");
    dismissDialog();
    window.calculate();
    if (!dialogShown || P.name != "Jupiter") {
        fprintf(stderr, "Invalid site was not rejected\n");
        return 1;
    }
    return 0;
}
