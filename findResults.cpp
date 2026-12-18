#include "stdafx.h"
#include "findResults.h"
#include "lexerStyles.h"
#include "theme.h"
#include "lang.h"
#include "shared/platform.h"
#include <algorithm>
#include <numeric>

#define MAX_LINE_LEN 512 // longer source lines are cut

enum { stText, stLineNo, stMatch, stTitle, stFile }; // styleFindResults[]

// the attributes of the styles of an editor (also of the hidden one with the styles of the results)
static void readAttrs(HWND hSci, std::array<CStyleAttr, 256>& attrs) {
	auto call = [hSci](UINT msg, WPARAM w) { return ::SendMessage(hSci, msg, w, 0); };
	auto backDef = (COLORREF)call(SCI_STYLEGETBACK, STYLE_DEFAULT);
	for( int style = 0; style < 256; style++ ) {
		CStyleAttr& a = attrs[style];
		a.fore = (COLORREF)call(SCI_STYLEGETFORE, style);
		a.back = (COLORREF)call(SCI_STYLEGETBACK, style);
		a.bBack = a.back != backDef; // else the background of the list: JS/CSS in HTML, {{...}}
		a.font = (call(SCI_STYLEGETBOLD, style) ? 1 : 0) | (call(SCI_STYLEGETITALIC, style) ? 2 : 0);
	}
}

/////////////////////////////////////////////////////////////////////
// CFindResults: the list

void CFindResults::Create(HWND hParent, const CResultsLook* pLook) {
	m_pLook = pLook;
	m_list.CreateEx(hParent, WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS,
			WS_EX_CLIENTEDGE);
	m_list.SetFont(pLook->hFont);
	m_list.SetUnicodeFormat(); // LVN_GETDISPINFOW
	m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
	m_list.HideFocusRect();
	m_list.InsertColumnW(0, nullptr, g_dpi.scale(40)); // the line numbers
	m_list.InsertColumnW(1, nullptr, g_dpi.scale(40)); // the text: the rest of the width
	SetWindowSubclass(m_list.hWnd(), ListProc, 1, (DWORD_PTR)this);
	applyTheme();
}

void CFindResults::applyTheme() const {
	g_theme.applySci(m_list.hWnd()); // scrollbars + no 3D border in dark mode
	m_list.SetColors(g_theme.paneBack(), g_theme.isDark() ? CTheme::clrText : GetSysColor(COLOR_WINDOWTEXT));
	m_list.Invalidate();
}

void CFindResults::SetupStyles() {
	for( auto& file : m_files )
		if( file.hSci && ::IsWindow(file.hSci) )
			readAttrs(file.hSci, file.attrs);
	m_list.SetColumnWidth(0, lineNoWidth()); // the font of the line numbers
	fitColumns();
	m_list.Invalidate();
}

string CFindResults::EscapeTitle(string s) {
	replaceStr(s, "\r", "\\r"); // extended mode: one line
	replaceStr(s, "\n", "\\n");
	replaceStr(s, "\t", "\\t");
	return s;
}

void CFindResults::Clear() {
	m_files.clear();
	m_results.clear();
	m_rows.clear();
	m_order.clear();
	m_folders.clear();
	m_bFolders = false;
	m_clickRow = -1;
	ResetShown();
	m_list.SetItemCountEx(0);
}

void CFindResults::onSciClosed(HWND hSci) {
	for( auto& file : m_files )
		if( file.hSci == hSci )
			file.hSci = nullptr; // its styles are kept
}

void CFindResults::Fill(const string& sWhat, const string& sMatches, CSciWrapper& src, const string& sFile,
		const vector<Sci_CharacterRange>& ranges) {
	Begin();
	AddFile(src, src.hWnd(), sFile, ranges, false);

	string sTitle = EscapeTitle(src.getEncoding() == encAnsi ? a2utf(sWhat) : sWhat);
	sTitle += " - " + Format(sMatches.c_str(), m_cntMatches);
	if( !m_results.empty() )
		sTitle += ", " + Format(tr("%i lines").c_str(), (int)m_results.size());
	if( !sFile.empty() )
		sTitle += " - " + ExtractFileName(sFile);
	End(sTitle);
}

void CFindResults::Begin() {
	m_bFilling = true;
	Clear(); // nothing is drawn from the old results, while the files are opened
	m_cntMatches = m_cntFiles = 0;
	m_cntAllFiles = -1;
	m_bHeaders = false;
	m_sDir.clear();
}

// the source line as shown, with its styles and the columns of its matches
static void copyLine(CSciWrapper& src, CFindResult& res, bool bAnsi, int tabWidth) {
	int lineStart = src.PositionFromLine(res.line);
	string sLine = src.GetTextRange(lineStart, src.GetLineEndPosition(res.line));
	int trim = (int)min(sLine.find_first_not_of(" \t"), sLine.size()); // leading spaces aren't copied: drawn as the indent
	res.indent = 0;
	for( int i = 0; i < trim; i++ )
		res.indent = sLine[i] == '\t' ? (res.indent / tabWidth + 1) * tabWidth : res.indent + 1;
	sLine.erase(0, trim);
	bool bCut = false;
	if( sLine.size() > MAX_LINE_LEN ) {
		size_t len = MAX_LINE_LEN;
		while( !bAnsi && len > 0 && ((unsigned char)sLine[len] & 0xC0) == 0x80 ) // don't cut an utf-8 char
			len--;
		sLine.resize(len);
		bCut = true;
	}
	int n = (int)sLine.size();
	string styles(n, '\0'); // of the bytes
	if( n ) {
		string cells(2 * n + 2, '\0'); // char, style
		Sci_TextRange tr;
		tr.chrg.cpMin = lineStart + trim;
		tr.chrg.cpMax = lineStart + trim + n;
		tr.lpstrText = &cells[0];
		src.Call(SCI_GETSTYLEDTEXT, 0, (intptr_t)&tr);
		for( int i = 0; i < n; i++ )
			styles[i] = cells[2 * i + 1];
	}

	// the pieces, where a style or a match starts or ends: converted to utf-16 one by one, so the columns are known
	auto clampN = [n](int i) { return max(0, min(i, n)); };
	vector<int> cuts = {0, n};
	for( int i = 1; i < n; i++ )
		if( styles[i] != styles[i - 1] )
			cuts.push_back(i);
	for( const auto& m : res.matches ) {
		cuts.push_back(clampN(m.offset - trim));
		cuts.push_back(clampN(m.offset - trim + m.len));
	}
	ranges::sort(cuts);
	cuts.erase(ranges::unique(cuts).begin(), cuts.end());
	vector<int> colOf(n + 1, 0); // byte -> char, at the cuts
	for( size_t k = 0; k + 1 < cuts.size(); k++ ) {
		int a = cuts[k], b = cuts[k + 1];
		colOf[a] = (int)res.wsText.size();
		string s = sLine.substr(a, b - a);
		wstring ws = bAnsi ? a2w(s) : utf2w(s);
		res.wsText += ws;
		res.styles.append(ws.size(), styles[a]);
	}
	colOf[n] = (int)res.wsText.size();
	for( auto& ch : res.wsText )
		if( ch < ' ' ) // tabs: one space, as in the outline
			ch = ' ';
	for( auto& m : res.matches ) {
		int a = m.offset - trim;
		if( a > n || (bCut && a >= n) )
			m.col = m.colEnd = -1;
		else {
			m.col = colOf[clampN(a)];
			m.colEnd = colOf[clampN(a + m.len)];
		}
	}
}

void CFindResults::AddFile(CSciWrapper& src, HWND hSci, const string& sFile, const vector<Sci_CharacterRange>& ranges,
		bool bHeader) {
	if( ranges.empty() && !bHeader ) // in files: a file without matches has its row "path (0)"
		return;
	if( !ranges.empty() )
		m_cntFiles++;
	m_cntMatches += (int)ranges.size();
	if( bHeader )
		m_bHeaders = true;
	bool bAnsi = src.getEncoding() == encAnsi; // ANSI is the only encoding, which Scintilla doesn't keep as utf-8

	int iFile = (int)m_files.size();
	m_files.emplace_back();
	CFindFile& file = m_files.back();
	file.sFile = sFile;
	file.hSci = hSci;
	file.first = (int)m_results.size();
	file.cntMatches = (int)ranges.size();
	file.bHeader = bHeader;
	file.bCollapsed = false;
	if( bHeader ) { // its folder: the files of a folder are searched one after another, so from the last folder back
		size_t slash = sFile.find_last_of("\\/");
		string sDir = slash == string::npos ? string() : sFile.substr(0, slash);
		auto it = ranges::find_if(m_folders.rbegin(), m_folders.rend(),
				[&](const CFindFolder& f) { return _stricmp(f.sDir.c_str(), sDir.c_str()) == 0; });
		if( it == m_folders.rend() ) {
			m_folders.push_back({sDir});
			file.iFolder = (int)m_folders.size() - 1;
		} else
			file.iFolder = (int)(m_folders.rend() - it) - 1;
		m_folders[file.iFolder].cntMatches += (int)ranges.size();
		if( !ranges.empty() )
			m_folders[file.iFolder].cntFiles++;
	}
	readAttrs(src.hWnd(), file.attrs);

	// group the matches by lines
	for( const auto& r : ranges ) {
		int line = src.LineFromPosition(r.cpMin);
		if( (int)m_results.size() == file.first || m_results.back().line != line )
			m_results.push_back({iFile, line});
		int lineStart = src.PositionFromLine(line);
		m_results.back().matches.push_back({(int)r.cpMin - lineStart, (int)(r.cpMax - r.cpMin), -1, -1});
	}
	file.cnt = (int)m_results.size() - file.first;
	if( !file.cnt )
		return;

	// the lexer styles only the shown part of the editor: up to the last match
	src.ColorizeTo(src.GetLineEndPosition(m_results.back().line));
	int tabWidth = max((int)src.Call(SCI_GETTABWIDTH), 1);
	file.minIndent = INT_MAX;
	for( int i = file.first; i < (int)m_results.size(); i++ ) {
		copyLine(src, m_results[i], bAnsi, tabWidth);
		file.minIndent = min(file.minIndent, m_results[i].indent);
	}
}

void CFindResults::End(const string& sTitle) {
	m_sTitle = sTitle;
	m_wsTitle = utf2w(sTitle);
	rebuildRows(true);
	m_list.SetColumnWidth(0, lineNoWidth());
	fitColumns();
	selectRow(0); // the title: no result is shown yet
	m_bFilling = false;
	// all the rows again: the list was empty, while the files were opened
	RedrawWindow(m_list.hWnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
}

void CFindResults::sortFiles() {
	m_order.resize(m_files.size());
	std::iota(m_order.begin(), m_order.end(), 0);
	if( !m_bHeaders )
		return;
	if( m_sort == sortName || m_sort == sortExt ) { // case-insensitive: [the extension,] the name, the path
		vector<wstring> exts, names, paths;
		for( const auto& f : m_files ) {
			paths.push_back(utf2w(f.sFile));
			names.push_back(utf2w(ExtractFileName(f.sFile)));
			size_t dot = names.back().rfind(L'.');
			exts.push_back(dot == wstring::npos ? wstring() : names.back().substr(dot + 1)); // no extension: first
		}
		bool bExt = m_sort == sortExt;
		ranges::stable_sort(m_order, [&](int a, int b) {
			int c = bExt ? _wcsicmp(exts[a].c_str(), exts[b].c_str()) : 0;
			if( !c )
				c = _wcsicmp(names[a].c_str(), names[b].c_str());
			return c ? c < 0 : _wcsicmp(paths[a].c_str(), paths[b].c_str()) < 0;
		});
	} else
	if( m_sort == sortCount ) // the most matches first; the same count: as found
		ranges::stable_sort(m_order, [this](int a, int b) { return m_files[a].cntMatches > m_files[b].cntMatches; });

	// grouped by the folders (the order of the files in a folder is kept): as found, by the path, by the count
	vector<int> folders(m_folders.size());
	std::iota(folders.begin(), folders.end(), 0);
	if( m_sort == sortName || m_sort == sortExt ) {
		vector<wstring> dirs;
		for( const auto& f : m_folders )
			dirs.push_back(utf2w(f.sDir));
		ranges::stable_sort(folders, [&](int a, int b) { return _wcsicmp(dirs[a].c_str(), dirs[b].c_str()) < 0; });
	} else
	if( m_sort == sortCount )
		ranges::stable_sort(folders, [this](int a, int b) { return m_folders[a].cntMatches > m_folders[b].cntMatches; });
	vector<int> rank(m_folders.size());
	for( int k = 0; k < (int)folders.size(); k++ )
		rank[folders[k]] = k;
	ranges::stable_sort(m_order, [&](int a, int b) {
		int fa = m_files[a].iFolder, fb = m_files[b].iFolder;
		return (fa >= 0 ? rank[fa] : -1) < (fb >= 0 ? rank[fb] : -1);
	});
}

void CFindResults::SetView(int sort, bool bShowEmpty) {
	if( sort == m_sort && bShowEmpty == m_bShowEmpty )
		return;
	m_sort = sort;
	m_bShowEmpty = bShowEmpty;
	if( !m_list.hWnd() || m_bFilling )
		return;
	sortFiles();
	refold();
}

void CFindResults::rebuildRows(bool bNew) {
	if( m_order.size() != m_files.size() )
		sortFiles();
	m_rows.clear();
	m_clickRow = -1;
	m_rows.push_back({rowTitle, 0});
	int cntShown = 0;
	for( int i = 0; i < (int)m_files.size(); i++ )
		if( m_files[i].bHeader && isFileShown(i) )
			cntShown++;
	m_bFolders = cntShown > 1;
	int iFolder = -1; // of the last folder row
	for( int i : m_order ) {
		if( !isFileShown(i) )
			continue;
		const CFindFile& file = m_files[i];
		if( m_bFolders && file.iFolder >= 0 ) {
			if( file.iFolder != iFolder ) {
				iFolder = file.iFolder;
				m_rows.push_back({rowFolder, iFolder});
			}
			if( m_folders[iFolder].bCollapsed )
				continue;
		}
		if( file.bHeader )
			m_rows.push_back({rowFile, i});
		if( !file.bHeader || !file.bCollapsed )
			for( int r = file.first; r < file.first + file.cnt; r++ )
				m_rows.push_back({rowResult, r});
	}
	// a new count from 0: the list has to compute its scroll and its visible rows again (no LVSICF_NOSCROLL)
	m_list.SetItemCountEx((int)m_rows.size(), bNew ? 0 : LVSICF_NOSCROLL);
	fitColumns(); // the vertical scrollbar can come or go
	m_list.Invalidate(false);
}

int CFindResults::rowOf(int type, int idx) const {
	for( int i = 0; i < (int)m_rows.size(); i++ )
		if( m_rows[i].type == type && m_rows[i].idx == idx )
			return i;
	return -1;
}

int CFindResults::fileOfRow(int row) const {
	if( row < 0 || row >= (int)m_rows.size() )
		return -1;
	const CRow& r = m_rows[row];
	if( r.type == rowFile )
		return r.idx;
	if( r.type == rowResult ) {
		int iFile = m_results[r.idx].iFile;
		return m_files[iFile].bHeader ? iFile : -1;
	}
	return -1;
}

void CFindResults::selectRow(int row) {
	bool bFilling = m_bFilling;
	m_bFilling = true; // not a navigation by the user
	m_list.ClearSelection();
	if( row >= 0 && row < (int)m_rows.size() ) {
		m_list.SelectItem(row);
		m_list.SetSelectionMark(row);
		if( m_list.GetClientRect().bottom > 0 )
			m_list.EnsureVisible(row, false);
		else // no height yet (the results pane is not laid out): the list would scroll to a wrong origin,
			m_bEnsureVisible = true; // its repaints would draw no rows and the first row would be moved down
	}
	m_bFilling = bFilling;
}

void CFindResults::fitColumns() const {
	if( m_bFitting ) // the width changes the scrollbars: WM_SIZE again
		return;
	m_bFitting = true;
	int w = max((int)(m_list.GetClientRect().right - m_list.GetColumnWidth(0)), g_dpi.scale(50));
	if( m_list.GetColumnWidth(1) != w )
		m_list.SetColumnWidth(1, w);
	m_bFitting = false;
}

int CFindResults::lineNoWidth() const {
	int maxLine = 1;
	for( const auto& res : m_results )
		maxLine = max(maxLine, res.line + 1);
	wstring ws(to_wstring(maxLine).size() + 1, L'9'); // + a digit of room: the current row is bold
	int w = m_list.GetStringWidth(ws) + g_dpi.scale(14);
	return max(w, g_dpi.scale(32)); // the fold glyph of the file rows
}

int CFindResults::glyphX(const RECT& r) {
	return r.left + g_dpi.scale(8);
}

int CFindResults::resultX(const RECT& r) const {
	return r.left + m_list.GetColumnWidth(0) + g_dpi.scale(6) + levelW() * (m_bFolders ? 2 : 1); // pad as the list view + the indent
}

int CFindResults::indentOf(const CFindResult& res) const {
	return min(res.indent - m_files[res.iFile].minIndent, maxIndent);
}

int CFindResults::textX(HDC hDC, const RECT& r, const CFindResult& res) const {
	int cols = indentOf(res);
	if( cols <= 0 )
		return resultX(r);
	HGDIOBJ hOld = SelectObject(hDC, m_pLook->font(0));
	SIZE size{};
	GetTextExtentPoint32W(hDC, L" ", 1, &size);
	SelectObject(hDC, hOld);
	return resultX(r) + cols * (int)size.cx;
}

/////////////////////////////////////////////////////////////////////
// the navigation

const CFindResult* CFindResults::GetCurResult(int& iMatch) const {
	iMatch = -1;
	int row = curRow();
	if( row < 0 || row >= (int)m_rows.size() || m_rows[row].type != rowResult )
		return nullptr;
	const CFindResult& res = m_results[m_rows[row].idx];
	iMatch = row == m_clickRow ? max(0, min(m_clickMatch, (int)res.matches.size() - 1)) : 0;
	return &res;
}

bool CFindResults::SelectNext(bool bNext) {
	// the results in the shown order of the files
	if( m_order.size() != m_files.size() )
		sortFiles();
	vector<int> seq; // in m_results
	vector<int> fileStart(m_files.size(), 0), folderStart(m_folders.size(), -1); // in seq
	seq.reserve(m_results.size());
	for( int f : m_order ) {
		fileStart[f] = (int)seq.size();
		if( int iFolder = m_files[f].iFolder; iFolder >= 0 && folderStart[iFolder] < 0 )
			folderStart[iFolder] = (int)seq.size();
		for( int r = m_files[f].first; r < m_files[f].first + m_files[f].cnt; r++ )
			seq.push_back(r);
	}
	int row = curRow();
	int k; // in seq
	if( row < 0 || row >= (int)m_rows.size() || m_rows[row].type == rowTitle )
		k = bNext ? 0 : -1;
	else
	if( m_rows[row].type == rowFolder )
		k = folderStart[m_rows[row].idx] - (bNext ? 0 : 1);
	else
	if( m_rows[row].type == rowFile )
		k = fileStart[m_rows[row].idx] - (bNext ? 0 : 1);
	else
		k = (int)(ranges::find(seq, m_rows[row].idx) - seq.begin()) + (bNext ? 1 : -1);
	if( k < 0 || k >= (int)seq.size() )
		return false;
	int target = seq[k]; // in m_results
	CFindFile& file = m_files[m_results[target].iFile];
	bool bFolded = file.bHeader && file.bCollapsed;
	CFindFolder* pFolder = m_bFolders && file.iFolder >= 0 ? &m_folders[file.iFolder] : nullptr;
	if( bFolded || (pFolder && pFolder->bCollapsed) ) { // the result is shown: its file and its folder are expanded
		file.bCollapsed = false;
		if( pFolder )
			pFolder->bCollapsed = false;
		bool bFilling = m_bFilling;
		m_bFilling = true;
		rebuildRows();
		m_bFilling = bFilling;
	}
	selectRow(rowOf(rowResult, target));
	return true;
}

bool CFindResults::isNewResult() {
	int iMatch;
	const CFindResult* pRes = GetCurResult(iMatch);
	int iRes = pRes ? (int)(pRes - m_results.data()) : -1;
	if( iRes == m_iShown && iMatch == m_iShownMatch )
		return false;
	m_iShown = iRes;
	m_iShownMatch = iMatch;
	return true;
}

/////////////////////////////////////////////////////////////////////
// the folding

bool CFindResults::foldTarget(int row, int& type, int& idx) const {
	if( row < 0 || row >= (int)m_rows.size() )
		return false;
	const CRow& r = m_rows[row];
	if( r.type == rowFolder || r.type == rowFile ) {
		type = r.type;
		idx = r.idx;
		return true;
	}
	int iFile = fileOfRow(row);
	if( iFile < 0 )
		return false;
	type = rowFile;
	idx = iFile;
	return true;
}

void CFindResults::refold() {
	int row = curRow();
	CRow key = row >= 0 && row < (int)m_rows.size() ? m_rows[row] : CRow{rowTitle, 0};
	bool bFilling = m_bFilling;
	m_bFilling = true;
	rebuildRows();
	int rowNew = rowOf(key.type, key.idx);
	if( rowNew < 0 && key.type == rowResult ) { // a hidden result: its file row, else its folder row
		key = {rowFile, m_results[key.idx].iFile};
		rowNew = rowOf(key.type, key.idx);
	}
	if( rowNew < 0 && key.type == rowFile && m_files[key.idx].iFolder >= 0 )
		rowNew = rowOf(rowFolder, m_files[key.idx].iFolder);
	selectRow(rowNew >= 0 ? rowNew : 0); // a hidden file without a folder row: the title
	m_bFilling = bFilling;
}

void CFindResults::setCollapsed(int type, int idx, bool bCollapse) {
	if( type == rowFolder ? idx < 0 || idx >= (int)m_folders.size()
			: idx < 0 || idx >= (int)m_files.size() || !m_files[idx].bHeader )
		return;
	bool& bCollapsed = type == rowFolder ? m_folders[idx].bCollapsed : m_files[idx].bCollapsed;
	if( bCollapsed == bCollapse )
		return;
	bCollapsed = bCollapse;
	refold();
}

bool CFindResults::ToggleFoldAtCaret() {
	int row = curRow();
	if( !isFoldRow(row) )
		return false;
	CRow r = m_rows[row];
	setCollapsed(r.type, r.idx, !isCollapsed(r.type, r.idx));
	return true;
}

bool CFindResults::FoldCur(int mode) {
	int type, idx;
	if( !foldTarget(curRow(), type, idx) )
		return false;
	setCollapsed(type, idx, mode == 0 ? !isCollapsed(type, idx) : mode == 1);
	return true;
}

int CFindResults::FoldState() const {
	int type, idx;
	if( !foldTarget(curRow(), type, idx) )
		return -1;
	return isCollapsed(type, idx) ? 0 : 1;
}

// the folders and the files
void CFindResults::FoldAll(int mode) {
	if( !m_bHeaders || m_files.empty() )
		return;
	if( m_order.size() != m_files.size() )
		sortFiles();
	const CFindFile& first = m_files[m_order[0]]; // toggle: as the first row
	bool bCollapsed = m_bFolders && first.iFolder >= 0 ? m_folders[first.iFolder].bCollapsed : first.bCollapsed;
	bool bCollapse = mode == 0 ? !bCollapsed : mode == 1;
	for( auto& file : m_files )
		file.bCollapsed = bCollapse;
	for( auto& folder : m_folders )
		folder.bCollapsed = bCollapse;
	refold();
}

int CFindResults::glyphRight(int row, const RECT& r) const {
	if( !isFoldRow(row) )
		return -1;
	int x = r.left + m_list.GetColumnWidth(0);
	if( m_rows[row].type == rowFile && m_bFolders ) // the glyph in the text column
		x += g_dpi.scale(6) + levelW();
	return x;
}

/////////////////////////////////////////////////////////////////////
// copy

wstring CFindResults::relPath(const string& sPath) const {
	size_t n = m_sDir.size();
	if( n && sPath.size() > n + 1 && (sPath[n] == '\\' || sPath[n] == '/')
			&& _strnicmp(sPath.c_str(), m_sDir.c_str(), n) == 0 )
		return utf2w(sPath.substr(n + 1));
	return utf2w(sPath);
}

wstring CFindResults::rowText(int row) {
	if( row < 0 || row >= (int)m_rows.size() )
		return wstring();
	const CRow& r = m_rows[row];
	if( r.type == rowTitle )
		return m_wsTitle;
	if( r.type == rowFolder )
		return utf2w(m_folders[r.idx].sDir) + L"\\ (" + to_wstring(m_folders[r.idx].cntFiles) + L": " + to_wstring(m_folders[r.idx].cntMatches) + L")";
	if( r.type == rowFile )
		return utf2w(m_files[r.idx].sFile) + L" (" + to_wstring(m_files[r.idx].cntMatches) + L")";
	const CFindResult& res = m_results[r.idx];
	return to_wstring(res.line + 1) + L": " + wstring(indentOf(res), L' ') + res.wsText;
}

// the row as shown: the paths relative to the searched folder, indented by its level (2 spaces)
wstring CFindResults::shownText(int row) const {
	const CRow& r = m_rows[row];
	if( r.type == rowTitle )
		return m_wsTitle;
	if( r.type == rowFolder ) {
		const CFindFolder& folder = m_folders[r.idx];
		return relPath(folder.sDir) + L"\\ [" + to_wstring(folder.cntFiles) + L"] (" + to_wstring(folder.cntMatches) + L")";
	}
	if( r.type == rowFile ) {
		const CFindFile& file = m_files[r.idx];
		wstring ws = m_bFolders ? L"  " + utf2w(ExtractFileName(file.sFile)) : relPath(file.sFile);
		return ws + L" (" + to_wstring(file.cntMatches) + L")";
	}
	const CFindResult& res = m_results[r.idx];
	int level = m_bFolders ? 2 : m_files[res.iFile].bHeader ? 1 : 0;
	return wstring(2 * level, L' ') + to_wstring(res.line + 1) + L": " + wstring(indentOf(res), L' ') + res.wsText;
}

void CFindResults::CopyShown() const {
	wstring ws;
	for( int i = 0; i < (int)m_rows.size(); i++ )
		ws += shownText(i) + L"\r\n";
	toClipboard(ws);
}

void CFindResults::Copy() {
	wstring ws;
	for( int i : m_list.GetSelectedItems() )
		ws += rowText(i) + L"\r\n";
	toClipboard(ws);
}

void CFindResults::toClipboard(const wstring& ws) const {
	if( ws.empty() || !::OpenClipboard(m_list.hWnd()) )
		return;
	::EmptyClipboard();
	size_t size = (ws.size() + 1) * sizeof(wchar_t);
	if( HGLOBAL hData = ::GlobalAlloc(GMEM_MOVEABLE, size) ) {
		memcpy(::GlobalLock(hData), ws.c_str(), size);
		::GlobalUnlock(hData);
		if( !::SetClipboardData(CF_UNICODETEXT, hData) )
			::GlobalFree(hData);
	}
	::CloseClipboard();
}

void CFindResults::SelectAll() {
	bool bFilling = m_bFilling;
	m_bFilling = true;
	m_list.SelectAll();
	m_bFilling = bFilling;
}

/////////////////////////////////////////////////////////////////////
// the drawing

template<class F> void CFindResults::forRuns(HDC hDC, const CFindResult& res, int x, F f) {
	const CFindFile& file = m_files[res.iFile];
	auto matchAt = [&res](int i) {
		for( int k = 0; k < (int)res.matches.size(); k++ ) {
			const CFindMatch& m = res.matches[k];
			if( m.col >= 0 && m.col <= i && i < m.colEnd )
				return k;
		}
		return -1;
	};
	int n = (int)res.wsText.size();
	for( int i = 0; i < n; ) {
		unsigned char style = (unsigned char)res.styles[i];
		int iMatch = matchAt(i);
		int j = i + 1;
		while( j < n && (unsigned char)res.styles[j] == style && matchAt(j) == iMatch )
			j++;
		CStyleAttr a = file.attrs[style];
		if( iMatch >= 0 )
			a.font |= m_pLook->match.font;
		SelectObject(hDC, m_pLook->font(a.font));
		SIZE size{};
		GetTextExtentPoint32W(hDC, res.wsText.c_str() + i, j - i, &size);
		if( !f(res.wsText.c_str() + i, j - i, x, (int)size.cx, a, iMatch) )
			return;
		x += size.cx;
		i = j;
	}
}

int CFindResults::matchFromX(int row, int x) {
	RECT r;
	if( row < 0 || row >= (int)m_rows.size() || m_rows[row].type != rowResult
			|| !m_list.GetItemRect(row, r) )
		return 0;
	int best = 0;
	HDC hDC = ::GetDC(m_list.hWnd());
	HGDIOBJ hOld = SelectObject(hDC, m_pLook->hFont);
	const CFindResult& res = m_results[m_rows[row].idx];
	forRuns(hDC, res, textX(hDC, r, res), [&](const wchar_t*, int, int xRun, int, const CStyleAttr&, int iMatch) {
		if( xRun > x )
			return false;
		if( iMatch >= 0 )
			best = iMatch;
		return true;
	});
	SelectObject(hDC, hOld);
	::ReleaseDC(m_list.hWnd(), hDC);
	return best;
}

// the selected rows: the selection color (strong with one readable text color if the list has the focus);
// the matches keep their background
void CFindResults::drawRow(HDC hDC, int row) {
	RECT r;
	if( row < 0 || row >= (int)m_rows.size() || !m_list.GetItemRect(row, r) )
		return;
	RECT rc = m_list.GetClientRect();
	r.right = max(r.right, rc.right);
	const CResultsLook& look = *m_pLook;
	bool bFocus = m_list.hasFocus();
	bool bSel = m_list.IsSelected(row);
	COLORREF clrPane = g_theme.paneBack();
	COLORREF clrSel = g_theme.selBack(bFocus);
	auto noColor = (COLORREF)-1;
	COLORREF foreSel = bSel && bFocus ? g_theme.selText() : noColor;
	int w0 = m_list.GetColumnWidth(0);
	int pad = g_dpi.scale(6); // as the list view

	int saved = SaveDC(hDC);
	IntersectClipRect(hDC, r.left, r.top, r.right, r.bottom);
	SetBkMode(hDC, OPAQUE);
	auto fill = [hDC](const RECT& rr, COLORREF clr) {
		SetBkColor(hDC, clr);
		ExtTextOutW(hDC, 0, 0, ETO_OPAQUE, &rr, nullptr, 0, nullptr);
	};
	auto text = [&](int x, const wchar_t* s, int len, int cx, COLORREF fore, COLORREF back) {
		RECT rr = {x, r.top, x + cx, r.bottom};
		SetBkColor(hDC, back);
		SetTextColor(hDC, fore);
		TEXTMETRICW tm{};
		GetTextMetricsW(hDC, &tm);
		ExtTextOutW(hDC, x, r.top + (r.bottom - r.top - tm.tmHeight) / 2, ETO_OPAQUE | ETO_CLIPPED, &rr, s, (UINT)len, nullptr);
		return x + cx;
	};
	auto plain = [&](int x, const wstring& ws, const CStyleAttr& a, COLORREF back) { // one style
		SelectObject(hDC, look.font(a.font));
		SIZE size{};
		GetTextExtentPoint32W(hDC, ws.c_str(), (int)ws.size(), &size);
		return text(x, ws.c_str(), (int)ws.size(), size.cx, foreSel != noColor ? foreSel : a.fore, back);
	};

	const CRow& rw = m_rows[row];
	if( rw.type == rowTitle ) {
		COLORREF back = bSel ? clrSel : look.title.bBack ? look.title.back : clrPane;
		fill(r, back);
		plain(r.left + w0 + pad, m_wsTitle, look.title, back); // in the text column, as the path of the file rows
	} else
	if( rw.type == rowFolder ) { // the fold glyph in the column of the line numbers, the folder over the text column
		const CFindFolder& folder = m_folders[rw.idx];
		COLORREF back = bSel ? clrSel : look.file.bBack ? look.file.back : clrPane;
		fill(r, back);
		CStyleAttr aGlyph = look.lineNo;
		aGlyph.font = 0;
		plain(glyphX(r), folder.bCollapsed ? L"\x25B8" : L"\x25BE", aGlyph, back); // right / down triangle
		int x = plain(r.left + w0 + pad, relPath(folder.sDir) + L"\\", look.file, back); // the searched folder: the full path
		plain(x, L" (" + to_wstring(folder.cntFiles) + L": " + to_wstring(folder.cntMatches) + L")", look.lineNo, back); // (files: matches)
	} else
	if( rw.type == rowFile ) { // without folders: the glyph in the column 0, the path; under a folder: the glyph and the name, indented
		const CFindFile& file = m_files[rw.idx];
		COLORREF back = bSel ? clrSel : look.file.bBack ? look.file.back : clrPane;
		fill(r, back);
		CStyleAttr aGlyph = look.lineNo;
		aGlyph.font = 0;
		int xText = r.left + w0 + pad;
		if( file.cnt ) // no glyph for a file without matches: nothing to fold
			plain(m_bFolders ? xText : glyphX(r), file.bCollapsed ? L"\x25B8" : L"\x25BE", aGlyph, back); // right / down triangle
		int x = m_bFolders ? plain(xText + levelW(), utf2w(ExtractFileName(file.sFile)), look.file, back)
		                   : plain(xText, relPath(file.sFile), look.file, back); // the full path is in the title
		plain(x, L" (" + to_wstring(file.cntMatches) + L")", look.lineNo, back);
	} else {
		const CFindResult& res = m_results[rw.idx];
		const CFindFile& file = m_files[res.iFile];

		// the line number: as in the editor, the current one bold
		const CStyleAttr& aNo = file.attrs[STYLE_LINENUMBER];
		RECT r0 = {r.left, r.top, r.left + w0, r.bottom};
		fill(r0, bSel ? g_theme.rowBack(aNo.back) : aNo.back);
		wstring wsNo = to_wstring(res.line + 1);
		SelectObject(hDC, look.fontBold(bSel));
		SetTextColor(hDC, aNo.fore);
		SetBkMode(hDC, TRANSPARENT);
		RECT rt = r0;
		rt.right -= pad;
		DrawTextW(hDC, wsNo.c_str(), (int)wsNo.size(), &rt, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		SetBkMode(hDC, OPAQUE);

		// the text: in the styles of its editor, the matches on the Match background
		RECT r1 = {r0.right, r.top, r.right, r.bottom};
		COLORREF back = bSel ? clrSel : clrPane;
		fill(r1, back);
		IntersectClipRect(hDC, r1.left, r1.top, r1.right, r1.bottom);
		forRuns(hDC, res, textX(hDC, r, res), [&](const wchar_t* s, int len, int x, int cx, const CStyleAttr& a, int iMatch) {
			COLORREF b = a.bBack && !bSel ? a.back : back; // the background of the run without the match
			COLORREF f = foreSel != noColor ? foreSel : a.fore;
			if( iMatch >= 0 && look.match.bBack ) { // the Match background at 50 % over it, the colors of the editor
				b = CTheme::mix(look.match.back, b, 50);
				f = a.fore;
			}
			text(x, s, len, cx, f, b);
			return x + cx < r1.right;
		});
	}
	RestoreDC(hDC, saved);
}

LRESULT CFindResults::onCustomDraw(const NMLVCUSTOMDRAW* pCD) {
	switch( pCD->nmcd.dwDrawStage ) {
	case CDDS_PREPAINT:
		return CDRF_NOTIFYITEMDRAW;
	case CDDS_ITEMPREPAINT: // the whole row: the title and the file rows are over both columns
		drawRow(pCD->nmcd.hdc, (int)pCD->nmcd.dwItemSpec);
		return CDRF_SKIPDEFAULT;
	}
	return CDRF_DODEFAULT;
}

void CFindResults::onGetDispInfo(NMLVDISPINFOW* pDI) {
	LVITEMW& item = pDI->item;
	if( !(item.mask & LVIF_TEXT) || !item.pszText || item.cchTextMax <= 0 )
		return;
	item.pszText[0] = 0;
	int row = item.iItem;
	if( row < 0 || row >= (int)m_rows.size() )
		return;
	wstring ws;
	if( m_rows[row].type == rowResult ) {
		const CFindResult& res = m_results[m_rows[row].idx];
		ws = item.iSubItem == 0 ? to_wstring(res.line + 1) : res.wsText;
	} else
	if( item.iSubItem == 1 )
		ws = rowText(row);
	wcsncpy_s(item.pszText, item.cchTextMax, ws.c_str(), _TRUNCATE);
}

void CFindResults::PopupPoint(int &x, int &y) const {
	RECT r{};
	if (int row = curRow(); row >= 0)
		m_list.GetItemRect(row, r);
	POINT pt = {.x = r.left, .y = r.bottom};
	m_list.ClientToScreen(pt);
	x = pt.x;
	y = pt.y;
}

// Enter and Escape are for the parent; Left/Right fold the files;
// a click: the match under the mouse; Ctrl+click: the match is selected in the editor, the focus stays here
LRESULT CALLBACK CFindResults::ListProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
	auto* p = (CFindResults*)ref;
	switch( msg ) {
	case WM_KEYDOWN:
		if( wParam == VK_UP || wParam == VK_DOWN || wParam == VK_PRIOR || wParam == VK_NEXT || wParam == VK_HOME || wParam == VK_END )
			p->m_clickRow = -1; // the keyboard: the first match of the row
		if( wParam == VK_RETURN || wParam == VK_ESCAPE ) {
			::PostMessage(::GetParent(hWnd), WM_RESULTS_KEY, wParam, 0);
			return 0;
		}
		if( wParam == VK_LEFT || wParam == VK_RIGHT ) { // a folder/file row: collapse/expand;
			bool bLeft = wParam == VK_LEFT;        // Left on a result: its file row, on a collapsed file: its folder row
			int row = p->curRow();
			int type, idx;
			if( p->foldTarget(row, type, idx) ) {
				if( !p->isFoldRow(row) ) {
					if( bLeft )
						p->selectRow(p->rowOf(rowFile, idx));
				} else
				if( bLeft && type == rowFile && p->m_bFolders && (p->isCollapsed(type, idx) || !p->m_files[idx].cnt) )
					p->selectRow(p->rowOf(rowFolder, p->m_files[idx].iFolder));
				else
					p->setCollapsed(type, idx, bLeft);
			}
			return 0; // no horizontal scroll: the text column has the width of the list
		}
		break;
	case WM_CHAR:
		if( wParam == '\r' || wParam == VK_ESCAPE )
			return 0;
		break;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		LVHITTESTINFO hti{};
		hti.pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
		int row = p->m_list.HitTest(hti);
		if( row >= 0 && row < (int)p->m_rows.size() ) {
			RECT r;
			p->m_list.GetItemRect(row, r);
			if( int xGlyph = p->glyphRight(row, r); xGlyph >= 0 && hti.pt.x < xGlyph ) { // the fold glyph
				::SetFocus(hWnd);
				p->selectRow(row);
				CRow rw = p->m_rows[row];
				p->setCollapsed(rw.type, rw.idx, !p->isCollapsed(rw.type, rw.idx));
				return 0;
			}
			if( p->m_rows[row].type == rowResult ) {
				p->m_clickRow = row;
				p->m_clickMatch = p->matchFromX(row, hti.pt.x);
				if( wParam & MK_CONTROL ) {
					::SetFocus(hWnd);
					p->selectRow(row);
					::PostMessage(::GetParent(hWnd), WM_RESULTS_KEY, VK_RETURN, 1);
					return 0;
				}
			}
		}
		LRESULT lr = DefSubclassProc(hWnd, msg, wParam, lParam); // the list selects the row (and waits for a drag)
		if( msg == WM_LBUTTONDOWN ) // another match in the same row: no LVN_ITEMCHANGED
			::PostMessage(::GetParent(hWnd), WM_RESULTS_KEY, 0, 0);
		return lr;
	}
	case WM_SIZE: {
		LRESULT lr = DefSubclassProc(hWnd, msg, wParam, lParam);
		p->fitColumns();
		if( p->m_bEnsureVisible && HIWORD(lParam) > 0 ) { // a row was selected, while the list had no height
			p->m_bEnsureVisible = false;
			int row = p->curRow();
			p->m_list.EnsureVisible(row >= 0 ? row : 0, false);
		}
		return lr;
	}
	case WM_SETFOCUS:
	case WM_KILLFOCUS: { // the color of the selection
		LRESULT lr = DefSubclassProc(hWnd, msg, wParam, lParam);
		InvalidateRect(hWnd, nullptr, FALSE);
		return lr;
	}
	}
	return DefSubclassProc(hWnd, msg, wParam, lParam);
}

/////////////////////////////////////////////////////////////////////
// CResultsTabs

extern int TAB_H;

void CResultsTabs::Create(HWND hParent, HFONT hFont, int id) {
	m_hParent = hParent;
	m_tabs.Create(hParent, 0, 0, 0, 0, id);
	m_tabs.SetVisible(false);
	m_look.Create(hFont);
	m_sciStyles.Create(hParent); // never shown
}

CFindResults* CResultsTabs::FromHwnd(HWND hList) const {
	if( !hList )
		return nullptr;
	for( auto& p : m_vTabs )
		if( p->hWnd() == hList )
			return p.get();
	return nullptr;
}

int CResultsTabs::IndexOf(const CFindResults* p) const {
	for( int i = 0; i < count(); i++ )
		if( m_vTabs[i].get() == p )
			return i;
	return -1;
}

// "foo" -> "foo" or "foo" (matches | lines) [files / all files], one line, not too long; cnt<0: still searching
static wstring caption(const string& s, int cnt = -1, int lines = 0, int files = 0, int allFiles = -1) {
	wstring ws = utf2w(CFindResults::EscapeTitle(s));
	if( ws.size() > 30 )
		ws = ws.substr(0, 29) + L"\x2026"; // ...
//	ws = L"\"" + ws + L"\"";
//	if( cnt >= 0 )
//		ws += L" (" + to_wstring(cnt) + L" in " + to_wstring(lines) + L")";
//	if( cnt >= 0 && allFiles >= 0 ) // in files
//		ws += L" [" + to_wstring(files) + L" of " + to_wstring(allFiles) + L"]";
	return ws;
}

CFindResults& CResultsTabs::Prepare(const string& sCaption, bool bNewTab) {
	int i = m_iCur;
	if( bNewTab || i < 0 ) {
		auto p = make_unique<CFindResults>();
		p->Create(m_hParent, &m_look);
		m_vTabs.push_back(std::move(p));
		i = m_tabs.InsertItem(caption(sCaption));
	} else
		m_tabs.UpdateItem(i, caption(sCaption));
	m_vTabs[i]->m_sCaption = sCaption;
	m_vTabs[i]->InitView(m_sort, m_bShowEmpty);
	Select(i);
	return *m_vTabs[i];
}

void CResultsTabs::UpdateCaption(const CFindResults& res) {
	int i = IndexOf(&res);
	if( i >= 0 )
		m_tabs.UpdateItem(i, caption(res.m_sCaption, res.cntMatches(), res.cntLines(), res.cntFiles(), res.m_cntAllFiles));
}

void CResultsTabs::Select(int i) {
	if( i < 0 || i >= count() )
		return;
	if( m_tabs.GetCurSel() != i )
		m_tabs.SetCurSel(i);
	if( i == m_iCur )
		return;
	if( Cur() )
		::ShowWindow(Cur()->hWnd(), SW_HIDE);
	m_iCur = i;
	Move(m_rect.left, m_rect.top, m_rect.width(), m_rect.height());
	if( m_bVisible )
		::ShowWindow(Cur()->hWnd(), SW_SHOW);
}

void CResultsTabs::Close(int i) {
	if( i < 0 || i >= count() )
		return;
	bool bFocus = hasFocus();
	m_vTabs[i]->Destroy();
	m_vTabs.erase(m_vTabs.begin() + i);
	m_tabs.DeleteItem(i);
	if( i != m_iCur ) { // another tab: the current one stays
		if( i < m_iCur )
			m_iCur--;
		m_tabs.SetCurSel(m_iCur);
		return;
	}
	m_iCur = -1;
	Select(min(i, count() - 1)); // the next one, or the last one
	if( bFocus && Cur() )
		::SetFocus(Cur()->hWnd());
}

void CResultsTabs::Reorder() {
	vector<unique_ptr<CFindResults>> v;
	CFindResults* pCur = Cur();
	for( int i = 0; i < m_tabs.GetItemCount(); i++ ) {
		int idx = (int)m_tabs.GetItemParam(i); // the index before the drag
		v.push_back(std::move(m_vTabs[idx]));
		if( v.back().get() == pCur )
			m_iCur = i;
	}
	m_vTabs.swap(v);
}

void CResultsTabs::SetView(int sort, bool bShowEmpty) {
	m_sort = sort;
	m_bShowEmpty = bShowEmpty;
	for( auto& p : m_vTabs )
		p->SetView(sort, bShowEmpty);
}

void CResultsTabs::Show(bool bShow) {
	m_bVisible = bShow;
	m_tabs.SetVisible(bShow);
	if( Cur() )
		::ShowWindow(Cur()->hWnd(), bShow ? SW_SHOW : SW_HIDE);
}

void CResultsTabs::Move(int x, int y, int w, int h) {
	m_rect = CRect(x, y, w, h, true);
	m_tabs.Move(x, y, w, TAB_H);
	if( Cur() )
		::MoveWindow(Cur()->hWnd(), x, y + TAB_H, max(w, 0), max(h - TAB_H, 0), TRUE);
}

void CResultsTabs::SetupStyles() {
	if( m_sciStyles.hWnd() ) { // the styles of the results, as Scintilla gives them (dark mode)
		SetupLexerStyles(m_sciStyles, styleFindResults);
		std::array<CStyleAttr, 256> attrs;
		readAttrs(m_sciStyles.hWnd(), attrs);
		m_look.text = attrs[stText];
		m_look.lineNo = attrs[stLineNo];
		m_look.match = attrs[stMatch];
		m_look.title = attrs[stTitle];
		m_look.file = attrs[stFile];
	}
	for( auto& p : m_vTabs )
		p->SetupStyles();
}

void CResultsTabs::applyTheme() {
	g_theme.applyCtrl(m_tabs.GetToolTips());
	SetupStyles();
	for( auto& p : m_vTabs )
		p->applyTheme();
	m_tabs.Invalidate();
}

void CResultsTabs::onSciClosed(HWND hSci) const {
	for( auto& p : m_vTabs )
		p->onSciClosed(hSci);
}