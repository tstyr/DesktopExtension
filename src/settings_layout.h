#pragma once

namespace dx::ui {

enum class SettingsColumns { single, equal, action, slider, gallery };

struct SettingsRowMetrics {
    int equalColumnWidth;   // minimum column width of a grouped equal row
    int materialCardWidth;  // minimum column width of an ungrouped equal row
    int galleryThreeColumnWidth;
    int gutter;
    int cardPadding;
    int rowPadding;
    int topInset;
    int verticalPadding;
    int actionMinWidth;
    int actionMaxWidth;
    int sliderValueWidth;
    int editHeight;
};

struct SettingsRowLayout {
    SettingsColumns kind;
    int width;
    int rowHeight;
    int columns;
    int lines;
    bool grouped;

    int height() const { return rowHeight * lines; }
};

struct SettingsCell {
    int x, y, width, height;
};

// All dimensions are already scaled to pixels. Cells are relative to the row origin.
SettingsRowLayout measureSettingsRow(SettingsColumns kind, int count, bool grouped,
    int width, int rowHeight, const SettingsRowMetrics& metrics);
SettingsCell settingsCell(const SettingsRowLayout& row, int index, bool isEdit,
    const SettingsRowMetrics& metrics);

}
