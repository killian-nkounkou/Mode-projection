#pragma once

#include <obs.hpp>

#include <QDialog>
#include <QJsonObject>
#include <QTimer>

class LowerThirdsCanvas;
class QCheckBox;
class QComboBox;
class QFontComboBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QSpinBox;

/* Window that edits the style of the lower thirds page (lower-thirds.html)
 * used by one or more browser sources. A style is a JSON object with the
 * "band", "reference" and "text" boxes, in pixels of a 1920x1080 page. */
class LowerThirdsEditor : public QDialog {
	Q_OBJECT

public:
	explicit LowerThirdsEditor(QWidget *parent);
	~LowerThirdsEditor() override;

	/* Sends the saved style to the browser sources. */
	static void pushSavedStyle();
	/* Drops the preview source; must happen before OBS unloads sources. */
	void releasePreview();
	/* Esc, the close button and the title bar all end here. */
	void reject() override;

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	QWidget *createProperties();
	void createPreview();
	void sendPreview();
	void selectElement(const QString &name);
	void loadFields();
	void fieldsChanged();
	void boxChanged(const QString &name, const QRect &box);
	void chooseColor();
	void apply();

	void loadTemplates();
	void saveTemplates() const;
	void refreshTemplateList();
	void changeTemplate(int index);
	void duplicateTemplate();
	void renameTemplate();
	void removeTemplate();
	QJsonObject currentStyle() const;
	void setCurrentStyle(const QJsonObject &style);

	QJsonObject templates; /* name -> style */
	QString current;
	QString selected = QStringLiteral("text");
	bool loading = false;
	bool modified = false;

	OBSSourceAutoRelease preview;
	QTimer refresh;

	LowerThirdsCanvas *canvas = nullptr;
	QComboBox *templateBox = nullptr;
	QComboBox *elementBox = nullptr;
	QComboBox *sampleBox = nullptr;
	QSpinBox *xBox = nullptr;
	QSpinBox *yBox = nullptr;
	QSpinBox *wBox = nullptr;
	QSpinBox *hBox = nullptr;
	QWidget *textFields = nullptr;
	QFontComboBox *fontBox = nullptr;
	QSpinBox *sizeBox = nullptr;
	QCheckBox *boldBox = nullptr;
	QComboBox *alignBox = nullptr;
	QWidget *bandFields = nullptr;
	QSpinBox *opacityBox = nullptr;
	QSpinBox *radiusBox = nullptr;
	QPushButton *colorButton = nullptr;
	QLabel *status = nullptr;
};
