
#include <QImage>
#include <QByteArray>
#include <QThread>
#include <QFile>
#include <QMutex>
#include <QDataStream>
#include <QDir>
#include <QFileDialog>
#include <QLabel>

#include <libgen.h>
#include <cstring>
#include <cstdlib>

#include <constants.h>
#include <widgets/DrawingWidget.h>
#include <widgets/Background.h>
#include <widgets/FloatingWidget.h>
#include <widgets/FloatingSettings.h>
#include <widgets/Button.h>
#include <utils/Archive.h>
#include <utils/Settings.h>

#ifdef LIBARCHIVE
extern "C" {
    QString archive_target;

    void *save_all(void* arg) {
        if (!arg) return NULL;
        QString* filename = static_cast<QString*>(arg);
        drawing->saveAll(*filename);
        delete filename;
        return NULL;
    }

    void *load_archive(void* arg) {
        (void)arg;
        drawing->loadArchive(archive_target);
        return NULL;
    }
}
#endif

void openFile(QString filename) {
    if (!filename.isEmpty()) {
        drawing->clearAll();
        bgMenu->show();

        #ifdef QPRINTER
        if (filename.endsWith(".pdf")) {
            loadPdf(filename);
            drawing->goPage(0);
            drawing->pdfPath = filename;
            bgMenu->hide();
        } else {
        #endif
            archive_target = filename;
            load_archive(NULL);

        #ifdef QPRINTER
        }
        #endif
    }
}

class SaveThread : public QThread {
public:
    SaveThread(QString *path) {
        this->save_path = path;
    }

private:
    QString *save_path;

protected:
    void run() override {
        save_all((void*)save_path);
    }
};

void setupSaveLoad() {
    #ifdef LIBARCHIVE
    QLabel *save_wait = new QLabel(NULL, Qt::FramelessWindowHint | Qt::WindowSystemMenuHint);
    save_wait->setText(_("Saving. Please Wait..."));
    save_wait->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);

    toolButtons[SAVE] = create_button(SAVE, [=]() {
        QString filter = _("Pen Files (*.pen);;");
        #ifdef QPRINTER
        filter += _("PDF Files (*.pdf);;");
        #endif
        filter += _("All Files (*.*)");

        setHideMainWindow(true);
        floatingWidget->hide();
        floatingSettings->setHide();

        QString selectedFilter;
        QString file = QFileDialog::getSaveFileName(
            drawing,
            _("Save File"),
            QDir::homePath(),
            filter,
            &selectedFilter
        );

        if (selectedFilter.contains("pen") && !file.endsWith(".pen")) {
            file += ".pen";
        #ifdef QPRINTER
        } else if (selectedFilter.contains("pdf") && !file.endsWith(".pdf")) {
            file += ".pdf";
        #endif
        }

        // Save current page using goPage()
        drawing->goPage(drawing->getPageNum());

        // Creating a new thread
        archive_target = file;
        QString* thread_file = new QString(file);
        SaveThread *st = new SaveThread(thread_file);
        st->start();

        save_wait->showFullScreen();

        QObject::connect(st, &SaveThread::finished, [&]() {
            floatingWidget->show();
            setHideMainWindow(false);
            drawing->setPen(PEN);
            save_wait->hide();
        });
    });

    set_shortcut(toolButtons[SAVE], Qt::Key_S, Qt::ControlModifier);

    toolButtons[OPEN] = create_button(OPEN, [=]() {
        QString filter = _("Pen Files (*.pen);;");
        #ifdef QPRINTER
        filter += _("PDF Files (*.pdf);;");
        #endif
        filter += _("All Files (*.*)");

        setHideMainWindow(true);
        floatingWidget->hide();
        floatingSettings->setHide();

        QString filename = QFileDialog::getOpenFileName(
            drawing,
            _("Open File"),
            QDir::homePath(),
            filter
        );

        openFile(filename);

        floatingWidget->show();
        setHideMainWindow(false);
        drawing->setPen(PEN);
    });

    set_shortcut(toolButtons[OPEN], Qt::Key_O, Qt::ControlModifier);
    #endif
}

bool saveImageToFile(const QImage &image, const QString &imageFilePath) {
    QDir dir;

    char* fname = strdup(imageFilePath.toStdString().c_str());
    char* basedir = dirname(fname);

    dir.mkpath(QString::fromUtf8(basedir));
    free(fname);

    if (image.isNull()) {
        return false;
    }

    QFile imageFile(imageFilePath);

    if (!imageFile.open(QIODevice::WriteOnly)) {
        return false;
    }

    QByteArray imageData(
        reinterpret_cast<const char*>(image.constBits()),
        image.sizeInBytes()
    );

    QDataStream out(&imageFile);

    out << image.width()
        << image.height()
        << static_cast<int>(image.format())
        << imageData;

    imageFile.close();

    return true;
}

QImage loadImageFromFile(const QString &imageFilePath) {
    // Maximum image file size: 256 MiB
    const qint64 maxFileSize = 256LL * 1024 * 1024;

    // Maximum image dimensions
    const int maxImageDimension = 16384;

    QFile imageFile(imageFilePath);

    if (!imageFile.open(QIODevice::ReadOnly)) {
        return QImage();
    }

    // Validate file size before reading
    if (imageFile.size() <= 0 || imageFile.size() > maxFileSize) {
        imageFile.close();
        return QImage();
    }

    int width = 0;
    int height = 0;
    int format = 0;
    QByteArray loadedData;

    QDataStream in(&imageFile);
    in >> width >> height >> format >> loadedData;

    imageFile.close();

    // Validate serialized data
    if (in.status() != QDataStream::Ok) {
        return QImage();
    }

    // Validate image dimensions
    if (width <= 0 || height <= 0 ||
        width > maxImageDimension ||
        height > maxImageDimension) {
        return QImage();
    }

    // Validate image format and calculate required buffer size
    QImage rowImage(
        width,
        1,
        static_cast<QImage::Format>(format)
    );

    if (rowImage.isNull() || rowImage.bytesPerLine() <= 0) {
        return QImage();
    }

    qint64 requiredSize =
        static_cast<qint64>(rowImage.bytesPerLine()) * height;

    // Ensure the pixel data contains enough bytes
    if (requiredSize > loadedData.size()) {
        return QImage();
    }

    // Create image using the validated buffer
    QImage loadedImage(
        reinterpret_cast<const uchar*>(loadedData.constData()),
        width,
        height,
        static_cast<QImage::Format>(format)
    );

    if (loadedImage.isNull()) {
        return QImage();
    }

    return loadedImage.copy();
}
