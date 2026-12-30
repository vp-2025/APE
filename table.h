#pragma once

#include "sci.h"
#include "styleFonts.h"
#include <map>
#include <set>

// Table: the current file as a table, View > Table; a list view at the bottom of the main window, above the search results
// every line of the file is a row, the cells are separated by \t, ';', ',' (auto-detected or chosen) or spaces/tabs (chosen only: a run of them is one separator, leading/trailing ones are ignored)
// .htpasswd, .htgroups: the first separator of a line is ':', the next ones are ';' (the separator ':'); it is their "Auto"
// the first line can be the names of the columns (the popup menu, per file): it is the header then, not a row;
// so a row (an item of the list) is the line row+m_first; the public methods take/return lines, except selRow()
// "quoted" cells can contain the separator, "" is a quote
// the header of a column is its 1-based index or its name; the list is virtual (LVS_OWNERDATA): the cells are split when shown
// one cell is selected (not the whole row): the row is the selected item, the column is m_selCol, drawn by NM_CUSTOMDRAW;
// Left/Right move the cell, the caret in the editor selects its cell
// Ctrl+click on a cell selects its text in the editor; Escape closes the table
// the text of a cell is drawn in the styles of the editor (colors, bold, italic), like the outline
// the list column 0 is the line number (in the style of the line numbers of the editor), the cells are the list columns 1..m_cols:
// the data column col is the list column col+1; m_selCol, m_cols, Home/End, GetCellRange() are data columns

class CTable {
public:
	enum CSepMode { sepAuto, sepTab, sepSemicolon, sepComma, sepSpace }; // sepSpace: chosen only, not auto-detected
	struct CCell { int start, end; bool bQuoted; }; // bytes from the line start; a quoted one without the quotes
private:
	CListCtrl m_list;
	HWND m_hSci{};       // the editor, the table is built for
	bool m_bAnsi{};      // the encoding of the editor: ANSI is not utf-8 in Scintilla
	char m_sep{'\t'};    // the separator in use
	int m_cols{};
	int m_rows{};         // the items of the list: the lines without the header line
	int m_first{};        // 1: the first line is the header, the item i is the line i+1
	std::set<HWND> m_headerLine; // the editors, whose first line is the header
	std::map<HWND, int> m_fileSep; // the separator chosen per file, other files are not affected: sepSpace; any one for a colon file
	bool m_bColonFile{};  // the current file is .htpasswd/.htgroups: Auto is ':', then ';'
	bool m_bFilling{};
	// the styles of the editor, read when first used; cleared by Fill() and applyTheme()
	struct CAttr { bool bInit; COLORREF fore, back; bool bBack; int font; } m_attrs[256]{};
	CStyleFonts m_fonts; // the font of the list and its bold/italic variants
	const CAttr& attr(int style);
	void drawCell(HDC hDC, int row, int col, COLORREF back, COLORREF foreSel); // row: the item; foreSel -1: the colors of the styles
	void drawLineNo(HDC hDC, int row, bool bCurRow); // row: the item
	wstring columnName(int col); // the header line on: the cell of the first line, else (or empty) the 1-based index
	vector<int> dataOrder() const; // the data columns by the display order of the list (the columns can be dragged)
	int lineNoWidth() const;
	// cache: the last split line, LVN_GETDISPINFO asks for all the cells of a row one by one
	int m_cacheLine{-1};
	string m_cacheText;
	vector<CCell> m_cacheCells;
	static constexpr int maxCols = 1000;   // more columns are not shown
	static constexpr int maxScanLines = 100000; // the column count is taken from the first lines only

	int m_selCol{};      // the column of the selected cell (data column, not the display order)

	const vector<CCell>& cells(int line, string* pText = nullptr);
	void invalidateRow(int row) const;
	static LRESULT CALLBACK ListProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref);
public:
	static int SplitterH() { return g_dpi.scale(5); }
	int m_height{200};      // with the splitter
	bool m_bVisible{};      // View > Table; it is shown only if there is an editor
	int m_sepMode{sepAuto}; // the popup menu of the table, for all files but the colon ones; never sepSpace: see sepMode()

	static char DetectSep(CSciWrapper& sci);
	static void Split(const string& s, char sep, vector<CCell>& cells);

	void Create(HWND hParent, HFONT hFont);
	HWND hWnd() const { return m_list.hWnd(); }
	const CListCtrl& list() const { return m_list; }
	HWND hSci() const { return m_hSci; }
	char sep() const { return m_sep; }
	int sepMode() const; // of the current file
	void SetSepMode(int mode); // sepSpace or a colon file: for the current file only; then Fill()
	bool hasFocus() const { return m_list.hasFocus(); }
	bool isFilling() const { return m_bFilling; }
	void Show(bool bShow) const;
	bool isShown() const { return (m_list.GetStyle() & WS_VISIBLE) != 0; }
	void Move(int x, int y, int w, int h) const;
	void applyTheme();

	void Fill(CSciWrapper& sci, bool bColonFile); // the columns and the row count, the cells are read when shown
	void Clear();
	void onSciClosed(HWND hSci);
	// the cell of the line and the byte offset in the line (-1: the column is kept), scrolled into view; the editor is not moved
	void SelectCell(int line, int offset = -1);
	int selRow() const { return m_list.GetFocusedItem(); } // the item, not the line
	int selLine() const { int i = selRow(); return i < 0 ? -1 : i + m_first; }
	int LineOfItem(int item) const { return item < 0 ? -1 : item + m_first; }
	bool isHeaderLine(HWND hSci) const { return m_headerLine.contains(hSci); }
	void SetHeaderLine(HWND hSci, bool b) { if( b ) m_headerLine.insert(hSci); else m_headerLine.erase(hSci); } // then Fill()
	int selCol() const { return m_selCol; }
	void SetSelCol(int col);     // + scrolled into view
	void MoveSelCol(int delta);  // Left/Right: by the display order of the columns
	LRESULT onCustomDraw(NMLVCUSTOMDRAW* pCD); // only the selected cell is highlighted

	void PopupPoint(int& x, int& y) const;
private:
	LRESULT onHeaderDraw(NMCUSTOMDRAW* pCD) const;   // the header: its own background, the column of the selected cell marked
	void invalidateHeader() const { ::InvalidateRect(m_list.GetHeader(), nullptr, FALSE); }
public:

	// the cell of the editor text: positions in the editor; false if there is no such cell
	bool GetCellRange(CSciWrapper& sci, int line, int col, int& p1, int& p2);
	void onGetDispInfo(NMLVDISPINFOW* pDI);
};
