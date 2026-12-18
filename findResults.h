#pragma once

#include "sci.h"
#include "tabs.h"
#include "styleFonts.h"
#include <memory>
#include <array>

// Find/Replace results: an owner-drawn list view (report, virtual) at the bottom of the main window
//   "foo" - 3 matches in 2 lines - main.cpp      <- the title row, over both columns
//   v Z:\src\main.cpp (2)                         <- in files: a file row, collapses/expands its result rows
//     12 | some text with foo and foo             <- column 0: the line number; column 1: the rest of the width
//    140 | the other foo
// in files with more than one file shown, 3 levels: a folder row (relative to the searched folder) above its files
//   v Z:\src\ (5)                                 <- the searched folder itself: the full path
//     v main.cpp (2)                              <- the file rows show the name only
//    12 |   some text with foo and foo
//   v dialogs\ (3)
// the text of a result row is a copy of the source line, taken by the search, with the styles of its editor
// (colors, backgrounds, bold, italic, like the outline and the table); the matches get the Match style of the results;
// in files a file, which isn't opened in the editor, is loaded into a hidden editor and styled by its lexer;
// it is opened in the editor by a click on its result
// a result row shows/opens the file in the editor
// CResultsTabs: every search can have its own tab, the caption is the search string

#define WM_RESULTS_KEY (WM_USER+10) // to the parent: Enter or Escape in the results, wParam is the key;
                                    // VK_RETURN with lParam 1: Ctrl+click, the match is selected, the focus stays in the results;
                                    // 0: the focused row (or the clicked match) can be another one: shown in the editor (m_bSelectLine)

struct CFindMatch {
	int offset;      // bytes from the start of the source line
	int len;
	int col, colEnd; // chars in the shown text of the result, -1 if it is cut
};

// the search, which filled the results: Rerun opens the find dialog with it
struct CFindParams {
	wstring wsFind, wsReplace, wsFiles, wsPath; // as typed in the dialog
	LPARAM opts{};       // match case, whole word, mode: CFindDlg::getOptions()
	bool bReplace{};     // Replace All
	bool bInFiles{};
	bool bSubFolders{};
	bool bSelection{};   // in the selection, not in the whole file
	HWND hSci{};         // the editor searched in (not in files): Rerun searches there again
};

// a style of an editor or of the results, as it is drawn
struct CStyleAttr {
	COLORREF fore{}, back{};
	bool bBack{}; // its own background, else the background of the list
	int font{};   // bold | italic<<1
};

struct CFindResult {
	int iFile;      // in m_files
	int line;       // source line (0-based)
	vector<CFindMatch> matches;
	wstring wsText; // as shown: without the leading spaces, a long line cut, tabs and control chars as spaces
	string styles;  // the style of every char of wsText in the source editor
	int indent{};   // the leading spaces of the source line, in columns (tabs by the tab width of the editor)
};

struct CFindFile {
	string sFile;   // to open the file, if its tab is closed
	HWND hSci;      // source editor, to find the tab (also an untitled one); nullptr: closed
	int first, cnt; // its results: m_results[first, first+cnt)
	int cntMatches;
	int minIndent;  // the smallest indent of its results: the indents are shown relative to it
	bool bHeader;   // in files: a file row before its results
	bool bCollapsed;
	int iFolder{-1}; // in files: in m_folders
	std::array<CStyleAttr, 256> attrs; // the styles of the editor: read by the search, again by SetupStyles() while it is opened
};

// in files: the folder of some files, a row above them (if more than one file is shown)
struct CFindFolder {
	string sDir;        // the full path, utf-8, without the tail slash
	int cntMatches{};   // of its files
	int cntFiles{};     // its files with matches: the row shows (cntFiles: cntMatches)
	bool bCollapsed{};
};

// shared by the tabs: the fonts (CStyleFonts) and the styles of Options > Colors > Search Results
struct CResultsLook : CStyleFonts {
	CStyleAttr text, lineNo, match, title, file;
};

class CFindResults {
	CListCtrl m_list;
	const CResultsLook* m_pLook{};
	vector<CFindFile> m_files;
	vector<CFindResult> m_results;
	vector<CFindFolder> m_folders;
	enum { rowTitle, rowFolder, rowFile, rowResult };
	struct CRow { int type, idx; }; // idx: in m_folders, m_files or m_results
	vector<CRow> m_rows;            // the items of the list: a collapsed file has no result rows
	vector<int> m_order;            // in files: the shown order of m_files (sortFiles())
	int m_sort{};                   // sortSearch, sortName, sortCount, sortExt
	bool m_bShowEmpty{true};        // in files: the rows of the files without matches "path (0)"
	int m_iShown{-1}, m_iShownMatch{-1};
	int m_clickRow{-1}, m_clickMatch{}; // the match clicked in the row, else the first one is shown
	bool m_bFilling{};
	mutable bool m_bFitting{}; // fitColumns(): the column widths change the scrollbars -> WM_SIZE again
	bool m_bEnsureVisible{}; // a row was selected, while the list had no height: scrolled into view by WM_SIZE
	int m_cntMatches{}, m_cntFiles{};
	bool m_bHeaders{}; // file rows: folding
	bool m_bFolders{}; // folder rows: in files, more than one file is shown (rebuildRows())
	wstring m_wsTitle;

	void rebuildRows(bool bNew = false); // bNew: filled again, else a fold: the scroll position is kept
	void sortFiles();               // m_order by m_sort: grouped by the folders, the folders by m_sort too
	bool isFileShown(int iFile) const { const CFindFile& f = m_files[iFile]; return !f.bHeader || f.cntMatches || m_bShowEmpty; }
	int rowOf(int type, int idx) const;
	int fileOfRow(int row) const;   // the file of a file row or of a result row under a file row, else -1
	void selectRow(int row);        // the focused and the only selected one, scrolled into view; not a navigation
	// the folding of a folder (rowFolder) or a file (rowFile)
	bool foldTarget(int row, int& type, int& idx) const; // a folder/file row, a result row: its file; false if none
	bool isCollapsed(int type, int idx) const { return type == rowFolder ? m_folders[idx].bCollapsed : m_files[idx].bCollapsed; }
	void setCollapsed(int type, int idx, bool bCollapse);
	void refold(); // the rows again: the focused row is kept, else its shown file or folder
	int glyphRight(int row, const RECT& r) const; // a folder/file row: the right of its fold glyph (a click left of it folds); -1
	void fitColumns() const;              // the column 1 takes the rest of the width
	int lineNoWidth() const;

	static int glyphX(const RECT& r);      // the folder rows, the file rows without folders: the x of the fold glyph, in the column 0
	static int levelW() { return g_dpi.scale(16); } // the indent of a level: the file rows under a folder, the results
	static constexpr int maxIndent = 40; // columns: a deeper line is not moved further
	int resultX(const RECT& r) const; // the result rows: the x of the text, indented from the path of the file rows
	int indentOf(const CFindResult& res) const; // the shown indent in columns: relative to its file, limited
	int textX(HDC hDC, const RECT& r, const CFindResult& res) const; // resultX() + the indent of the line
	wstring rowText(int row);       // for Copy: the full paths
	wstring shownText(int row) const; // for CopyShown: as shown, indented by the level
	void toClipboard(const wstring& ws) const;
	wstring relPath(const string& sPath) const; // relative to m_sDir, else the full path
	void drawRow(HDC hDC, int row);
	// the runs of a result row from x: f(text, len, x, cx, attr, iMatch); the font of the run is selected into hDC
	template<class F> void forRuns(HDC hDC, const CFindResult& res, int x, F f);
	int matchFromX(int row, int x); // the last match starting left of x, or 0
	static LRESULT CALLBACK ListProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref);
public:
	string m_sTitle;   // the first row, utf-8: the tooltip of the tab
	string m_sCaption; // the search string, utf-8: the caption of the tab: "foo" (matches | lines) [files / all files]
	int m_cntAllFiles{-1}; // in files: the files searched; -1: one file, the caption has no [files]
	string m_sDir;         // in files: the searched folder, utf-8, set after Begin(): the file rows show the paths relative to it
	CFindParams m_params;

	// the files: as found, by the file name, by the count of matches (most first), by the extension;
	// the values are kept in the ini and are offsets of the commands ID_SEARCH_RESULTS_SORT_*
	enum { sortSearch, sortName, sortExt, sortCount };

	~CFindResults() { Destroy(); }
	void Create(HWND hParent, const CResultsLook* pLook);
	void Destroy() { m_list.Destroy(); }
	HWND hWnd() const { return m_list.hWnd(); }
	bool isEmpty() const { return m_results.empty(); }
	void applyTheme() const;
	void SetupStyles(); // the styles of the opened editors are read again (Colors, theme), redrawn

	// one file: sWhat is the start of the title, in the source encoding: "foo";
	// sMatches is a format with %i: "%i matches"; ranges are sorted positions in src
	void Fill(const string& sWhat, const string& sMatches, CSciWrapper& src, const string& sFile,
			const vector<Sci_CharacterRange>& ranges);

	// many files: Begin(), AddFile() for every file, End()
	void Begin();
	// hSci is the editor of the file or nullptr; bHeader: a row with the file name, also without matches: "path (0)"
	// the source lines are styled by the lexer of src (up to the last match) and copied with their styles
	void AddFile(CSciWrapper& src, HWND hSci, const string& sFile, const vector<Sci_CharacterRange>& ranges,
			bool bHeader);
	void End(const string& sTitle); // utf-8
	int cntMatches() const { return m_cntMatches; }
	int cntLines() const { return (int)m_results.size(); }
	int cntFiles() const { return m_cntFiles; }
	static string EscapeTitle(string s); // \r \n \t are shown as such

	void Clear();
	void onSciClosed(HWND hSci); // the tab is closed, its file is opened again by the next goto
	const CFindFile& FileOf(const CFindResult& res) const { return m_files[res.iFile]; }

	int curRow() const { return m_list.hWnd() ? m_list.GetFocusedItem() : -1; }
	// result of the focused row, or nullptr; iMatch is the clicked match or the first one
	const CFindResult* GetCurResult(int& iMatch) const;
	// focuses the next/prev result row (expands its file); false if there is none
	bool SelectNext(bool bNext);
	// true if the focused result is not the one shown last time
	bool isNewResult();
	void ResetShown() { m_iShown = m_iShownMatch = -1; }

	// folding of the files
	bool isFoldRow(int row) const { return row >= 0 && row < (int)m_rows.size() && (m_rows[row].type == rowFolder || m_rows[row].type == rowFile); }
	bool ToggleFoldAtCaret(); // true if the focused row is a folder/file row: toggled
	bool FoldCur(int mode);   // the folder/file of the focused row (the file of a result): 0 toggle, 1 collapse, 2 expand; false if none
	int FoldState() const;    // the folder/file of the focused row: 1 expanded, 0 collapsed, -1 none
	void FoldAll(int mode);   // 0 toggle (as the first file), 1 collapse, 2 expand
	bool hasFolding() const { return m_bHeaders; }

	// in files: the order of the files and the files without matches; InitView() before Begin()
	void InitView(int sort, bool bShowEmpty) { m_sort = sort; m_bShowEmpty = bShowEmpty; }
	void SetView(int sort, bool bShowEmpty); // the rows again, the focused row is kept

	// the selected rows as text
	bool hasSel() const { return m_list.hWnd() && m_list.GetSelectedCount() > 0; }
	void Copy();            // the selected rows, the full paths
	void CopyShown() const; // all the rows, which are not collapsed, as shown (indented)
	void SelectAll();

	bool isFilling() const { return m_bFilling; }
	LRESULT onCustomDraw(const NMLVCUSTOMDRAW* pCD);
	void onGetDispInfo(NMLVDISPINFOW* pDI);
	void PopupPoint(int& x, int &y) const;
};

// the find results at the bottom of the main window: tabs, the current tab's results under them
class CResultsTabs {
	CTabCtrlAdv m_tabs;
	vector<unique_ptr<CFindResults>> m_vTabs; // in the order of the tabs
	int m_iCur{-1};
	HWND m_hParent{};
	CRect m_rect; // tabs + results, in the parent
	CSciWrapper m_sciStyles; // hidden: the styles of Options > Colors > Search Results are applied to it and read back
	CResultsLook m_look;
public:
	static int SplitterH() { return g_dpi.scale(5); }
	int m_height{200}; // with the splitter
	bool m_bVisible{};
	bool m_bSelectLine{true}; // moving in the results selects the match in the editor, else only double-click/Enter
	int m_sort{CFindResults::sortSearch}; // in files, all the tabs: the order of the files
	bool m_bShowEmpty{true};  // in files, all the tabs: the files without matches are shown

	void Create(HWND hParent, HFONT hFont, int id);
	CTabCtrlAdv& tabs() { return m_tabs; }
	int count() const { return (int)m_vTabs.size(); }
	CFindResults* Cur() const { return m_iCur >= 0 ? m_vTabs[m_iCur].get() : nullptr; }
	CFindResults* Get(int i) const { return 0 <= i && i < count() ? m_vTabs[i].get() : nullptr; }
	CFindResults* FromHwnd(HWND hList) const; // the results with this list view
	int IndexOf(const CFindResults* p) const; // -1 if it is closed
	HWND hWndCur() const { return Cur() ? Cur()->hWnd() : nullptr; }
	bool hasFocus() const { return hWndCur() && ::GetFocus() == hWndCur(); }
	bool isEmpty() const { return !Cur() || Cur()->isEmpty(); }

	// the tab for the next search: a new one or the current one; sCaption is the search string, utf-8
	CFindResults& Prepare(const string& sCaption, bool bNewTab);
	void UpdateCaption(const CFindResults& res); // after the search: "foo" (12 | 9) [3 / 120]
	void Select(int i);
	void Close(int i);
	void Reorder(); // after drag & drop of a tab
	void SetView(int sort, bool bShowEmpty); // m_sort, m_bShowEmpty: for all the tabs
	void Show(bool bShow);
	void Move(int x, int y, int w, int h);
	void DrawItem(DRAWITEMSTRUCT* pDIS) { m_tabs.DrawItem(pDIS, false, false); }

	void SetupStyles(); // Options > Colors, the theme: also the styles of the editors
	void applyTheme();  // + scrollbars, border, tooltips
	void onSciClosed(HWND hSci) const;
};
