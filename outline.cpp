#include "stdafx.h"
#include "outline.h"
#include "theme.h"
#include "lexerStyles.h"
#include "shared/platform.h"

void COutline::Create(HWND hParent, HFONT hFont) {
	INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_TREEVIEW_CLASSES};
	InitCommonControlsEx(&icc);
	m_hTree = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
			WS_CHILD | WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS | TVS_NOHSCROLL | TVS_INFOTIP, // only the vertical scrollbar; TVN_GETINFOTIP: the count of the children
			0, 0, 0, 0, hParent, nullptr, g_hInst, nullptr);
	m_fonts.Create(hFont); // the comments, the template lines: bold, italic, bold italic
	::SendMessage(m_hTree, WM_SETFONT, (WPARAM)m_fonts.hFont, FALSE);
	applyTheme();
}

void COutline::applyTheme() const {
	g_theme.applySci(m_hTree); // scrollbars + no 3D border in dark mode
	bool bDark = g_theme.isDark();
	TreeView_SetBkColor(m_hTree, bDark ? CTheme::clrEditorBack : (COLORREF)-1);
	TreeView_SetTextColor(m_hTree, bDark ? CTheme::clrText : (COLORREF)-1);
	TreeView_SetLineColor(m_hTree, bDark ? CTheme::clrBorder : CLR_DEFAULT);
	InvalidateRect(m_hTree, nullptr, TRUE);
}

// the line as the item text: trimmed, tabs as spaces, not longer than maxLen
static wstring lineText(CSciWrapper& sci, int line, size_t maxLen = 200) {
	string s = sci.GetTextRange(sci.GetLineIndentPosition(line), sci.GetLineEndPosition(line));
	wstring ws = sci.getEncoding() == encAnsi ? a2w(s) : utf2w(s);
	for( auto& ch : ws )
		if( ch == '\t' )
			ch = ' ';
	while( !ws.empty() && ws.back() == ' ' )
		ws.pop_back();
	if( ws.size() > maxLen )
		ws = ws.substr(0, maxLen) + L"\x2026"; // ...
	return ws;
}

// the attributes of the styles of the editor, read once per Fill()
struct CStyleAttrs {
	struct CAttr { bool bInit; COLORREF fore, back; bool bBack; int font; } attrs[256]{};
	COLORREF backDef;
	explicit CStyleAttrs(const CSciWrapper& sci) : backDef((COLORREF)sci.Call(SCI_STYLEGETBACK, STYLE_DEFAULT)) {}
	const CAttr& get(const CSciWrapper& sci, int style);
};

const CStyleAttrs::CAttr & CStyleAttrs::get(const CSciWrapper &sci, int style) {
	CAttr& a = attrs[style & 0xFF];
	if( !a.bInit ) {
		a.bInit = true;
		a.fore = (COLORREF)sci.Call(SCI_STYLEGETFORE, style);
		a.back = (COLORREF)sci.Call(SCI_STYLEGETBACK, style);
		a.bBack = a.back != backDef; // the background of the tree, else: JS/CSS in HTML, {{...}}
		a.font = (sci.Call(SCI_STYLEGETBOLD, style) ? 1 : 0) | (sci.Call(SCI_STYLEGETITALIC, style) ? 2 : 0);
	}
	return a;
}

// appends the styles of a line as runs of its item text, which is size chars (trimmed, a long line is cut)
static void lineRuns(CSciWrapper& sci, int line, int size, CStyleAttrs& attrs, vector<COutline::CRun>& runs) {
	int a = sci.GetLineIndentPosition(line), b = sci.GetLineEndPosition(line);
	vector<COutline::CRun> v;
	if( a < b ) {
		string cells(2 * (b - a) + 2, '\0'); // char, style
		Sci_TextRange tr;
		tr.chrg.cpMin = a;
		tr.chrg.cpMax = b;
		tr.lpstrText = &cells[0];
		sci.Call(SCI_GETSTYLEDTEXT, 0, (intptr_t)&tr);
		bool bAnsi = sci.getEncoding() == encAnsi;
		for( int i = 0; i < b - a; ) {
			int style = (unsigned char)cells[2 * i + 1];
			string s;
			for( ; i < b - a && (unsigned char)cells[2 * i + 1] == style; i++ )
				s += cells[2 * i];
			int len = (int)(bAnsi ? a2w(s) : utf2w(s)).size(); // tabs are spaces in the item: the same length
			const auto& attr = attrs.get(sci, style);
			v.push_back({len, attr.fore, attr.back, attr.bBack, attr.font});
		}
	}
	int total = 0;
	for( auto& run : v ) {
		int len = min(run.len, size - total);
		if( len <= 0 )
			break;
		run.len = len;
		runs.push_back(run);
		total += len;
	}
	if( total < size ) // "..." of a long line, "(12)" of an empty header
		runs.push_back({size - total, (COLORREF)-1, 0, false, 0});
}

static bool isBlank(CSciWrapper& sci, int line) {
	return sci.GetLineIndentPosition(line) == sci.GetLineEndPosition(line);
}

// a template tag at the start: "{{- end}}" -> "end}}", "{% endif %}" -> "endif %}", "{{/if}}" -> "/if}}"; else ""
static wstring templateTag(const wstring& ws) {
	static const wchar_t* tags[] = { L"{{", L"{%", L"<%", L"<?" }; // go/handlebars, jinja/twig/liquid, asp/erb/jsp, php
	for( auto sz : tags )
		if( ws.compare(0, 2, sz) == 0 ) {
			size_t i = ws.find_first_not_of(L"-~=# ", 2); // "{{-" trim, "{{~", "<%=", "<%#"
			if( i != wstring::npos && sz[1] == '?' && _wcsnicmp(ws.c_str() + i, L"php", 3) == 0 )
				i = ws.find_first_not_of(L' ', i + 3);
			return i == wstring::npos ? wstring() : ws.substr(i);
		}
	return wstring();
}

// the last line of a fold, which only closes it: "}", "} // foo", "});", "</div>", "*/", "/>", "end;", "{{- end}}"
static bool isClosing(CSciWrapper& sci, int line, int lvl, const wstring& ws) {
	if( !ws.empty() && wcschr(L"})]", ws[0]) && ws.find_first_not_of(L"})]; ,") == wstring::npos ) // }; }) ], ...
		return true;
	if ( ws.size()>=3 && startsWith(ws,L"```") )
		return true;
	int lvl1 = sci.GetLineCount()>line+1 ? sci.GetFoldLevelNum(line + 1) : 0;
	int lvl2 = sci.GetLineCount()>line+2 ? sci.GetFoldLevelNum(line + 2) : 0;
	if (ws.size() >= 3 && startsWith(ws, L"---")) {
		if (lvl > lvl1 || lvl > lvl2)
			return true;
	}
	if( lvl <= lvl1 )
		return false; // not the end of the fold
	auto starts = [&ws](const wchar_t* sz) { return ws.compare(0, wcslen(sz), sz) == 0; };
	if( ws[0] == '}' || ws[0] == ')' || ws[0] == ']' || starts(L"</") || starts(L"*/") || starts(L"/>") || starts(L"-->") )
		return true;
	if( ws.size() >= 3 && _wcsnicmp(ws.c_str(), L"end", 3) == 0 && (ws.size() == 3 || !(iswalnum(ws[3]) || ws[3] == '_')) )
		return true;
	wstring tag = templateTag(ws);
	return (!tag.empty() && tag[0] == '/') // {{/if}}
		|| _wcsnicmp(tag.c_str(), L"end", 3) == 0; // {{end}}, {% endif %}, <% end %>, <?php endif; ?>
}

// a header with "{" alone gets the previous line: "void foo() {"
static bool isBraceHeader(const wstring& ws) {
	return !ws.empty() && (ws[0] == '{' || ws[0] == '(' || ws[0] == '[') && ws.size() <= 2;
}

void COutline::Fill(CSciWrapper& sci) {
	saveCollapsed();
	m_bFilling = true;
	::SendMessage(m_hTree, WM_SETREDRAW, FALSE, 0);
	deleteAll();
	m_lineToItem.clear();
	m_headers.clear();
	m_styled.clear();
	m_hSci = sci.hWnd();

	sci.ColorizeTo(-1); // the fold levels are set by the lexer
	CStyleAttrs attrs(sci);
	const set<wstring>& collapsed = m_collapsed[m_hSci];
	// last: the last child inserted, as hInsertAfter: TVI_LAST walks all the siblings, slow for a fold with thousands of lines
	struct CParent { int level; HTREEITEM h; wstring path; HTREEITEM last; };
	vector<CParent> parents;
	HTREEITEM lastRoot = nullptr; // the last item at the root
	vector<HTREEITEM> expand; // after the children are inserted
	int cnt = sci.GetLineCount();
	bool bAllLines = cnt <= maxAllLines; // a big file: only the headers
	for( int line = 0; line < cnt; line++ ) {
		int lvl = sci.GetFoldLevel(line);
		bool bHeader = (lvl & SC_FOLDLEVELHEADERFLAG) != 0;
		if( !bHeader && (!bAllLines || isBlank(sci, line)) )
			continue;
		lvl &= SC_FOLDLEVELNUMBERMASK;

		int lineItem = line; // the item goes there
		wstring ws;
		size_t lenPrev = 0; // "void foo()" of "void foo() {"
		if( bHeader ) {
			ws = lineText(sci, line);
			if( isBraceHeader(ws) ) {
				int prev = line - 1;
				while( prev >= 0 && isBlank(sci, prev) )
					prev--;
				if( prev >= 0 && !sci.IsFoldHeader(prev) ) {
					wstring wsPrev = lineText(sci, prev);
					lenPrev = wsPrev.size();
					ws = wsPrev + L" " + ws;
					lineItem = prev;
				}
			}
			if( ws.empty() )
				ws = L"(" + to_wstring(line + 1) + L")";
		} else {
			ws = lineText(sci, line);
			if( !m_bShowClosing && isClosing(sci, line, lvl, ws) )
				continue;
			int next = line + 1; // "void foo()" before "{" alone: it is in the item of "{"
			while( next < cnt && isBlank(sci, next) )
				next++;
			if( next < cnt && sci.IsFoldHeader(next) && isBraceHeader(lineText(sci, next)) )
				continue;
		}
		while( !parents.empty() && parents.back().level >= lvl )
			parents.pop_back();

		TVINSERTSTRUCTW is{};
		is.hParent = parents.empty() ? TVI_ROOT : parents.back().h;
		HTREEITEM& last = parents.empty() ? lastRoot : parents.back().last;
		is.hInsertAfter = last ? last : TVI_LAST;
		is.item.mask = TVIF_TEXT | TVIF_PARAM;
		is.item.pszText = (LPWSTR)ws.c_str();
		is.item.lParam = lineItem;
		auto h = (HTREEITEM)::SendMessageW(m_hTree, TVM_INSERTITEMW, 0, (LPARAM)&is);
		if( !h )
			break;
		last = h;
		m_lineToItem[line] = h;
		if( lineItem != line )
			m_lineToItem[lineItem] = h;
		vector<CRun> runs; // as in the editor
		if( lineItem != line ) {
			lineRuns(sci, lineItem, (int)lenPrev, attrs, runs);
			runs.push_back({1, (COLORREF)-1, 0, false, 0}); // " "
			lineRuns(sci, line, (int)(ws.size() - lenPrev - 1), attrs, runs);
		} else
			lineRuns(sci, line, (int)ws.size(), attrs, runs);
		m_styled[h] = std::move(runs);
		if( !bHeader )
			continue;

		m_headers[h] = line;
		wstring path = (parents.empty() ? wstring() : parents.back().path + L"\n") + ws;
		if( m_bSyncFold ? sci.GetFoldExpanded(line) : !collapsed.contains(path) ) // as in the editor, or as it was
			expand.push_back(h);
		parents.push_back({lvl, h, path, nullptr});
	}
	for( HTREEITEM h : expand ) // the items without children are not expanded by the tree
		TreeView_Expand(m_hTree, h, TVE_EXPAND);

	::SendMessage(m_hTree, WM_SETREDRAW, TRUE, 0);
	InvalidateRect(m_hTree, nullptr, TRUE);
	m_bFilling = false;
}

// fast: without a selection the tree does not select the next item for every deleted one
void COutline::deleteAll() const {
	TreeView_SelectItem(m_hTree, nullptr);
	TreeView_DeleteAllItems(m_hTree);
}

void COutline::Clear() {
	saveCollapsed();
	m_bFilling = true;
	::SendMessage(m_hTree, WM_SETREDRAW, FALSE, 0);
	deleteAll();
	::SendMessage(m_hTree, WM_SETREDRAW, TRUE, 0);
	InvalidateRect(m_hTree, nullptr, TRUE);
	m_bFilling = false;
	m_lineToItem.clear();
	m_headers.clear();
	m_styled.clear();
	m_hSci = nullptr;
}

void COutline::onSciClosed(HWND hSci) {
	if( m_hSci == hSci )
		Clear();
	m_collapsed.erase(hSci);
}

wstring COutline::ItemText(HTREEITEM h) const {
	wchar_t buf[512]{};
	TVITEMW tvi{};
	tvi.hItem = h;
	tvi.mask = TVIF_TEXT;
	tvi.pszText = buf;
	tvi.cchTextMax = 512;
	::SendMessageW(m_hTree, TVM_GETITEMW, 0, (LPARAM)&tvi);
	return buf;
}

wstring COutline::ItemPath(HTREEITEM h) const {
	wstring path = ItemText(h);
	while( (h = TreeView_GetParent(m_hTree, h)) != nullptr )
		path = ItemText(h) + L"\n" + path;
	return path;
}

void COutline::saveCollapsed() {
	if( m_bSyncFold || !m_hSci )
		return;
	set<wstring>& collapsed = m_collapsed[m_hSci];
	collapsed.clear();
	for( auto& it : m_headers )
		if( TreeView_GetChild(m_hTree, it.first) && !(TreeView_GetItemState(m_hTree, it.first, TVIS_EXPANDED) & TVIS_EXPANDED) )
			collapsed.insert(ItemPath(it.first));
}

void COutline::expandChildren(HTREEITEM h, bool bExpand) {
	for( HTREEITEM c = TreeView_GetChild(m_hTree, h); c; c = TreeView_GetNextSibling(m_hTree, c) )
		if( TreeView_GetChild(m_hTree, c) ) {
			expandChildren(c, bExpand);
			TreeView_Expand(m_hTree, c, bExpand ? TVE_EXPAND : TVE_COLLAPSE);
		}
}

void COutline::ExpandAll(bool bExpand) {
	m_bFilling = true;
	::SendMessage(m_hTree, WM_SETREDRAW, FALSE, 0);
	for( auto& it : m_headers )
		if( TreeView_GetChild(m_hTree, it.first) )
			TreeView_Expand(m_hTree, it.first, bExpand ? TVE_EXPAND : TVE_COLLAPSE);
	::SendMessage(m_hTree, WM_SETREDRAW, TRUE, 0);
	InvalidateRect(m_hTree, nullptr, TRUE);
	m_bFilling = false;
	if( HTREEITEM h = TreeView_GetSelection(m_hTree) )
		TreeView_EnsureVisible(m_hTree, h);
}

void COutline::SelectLine(CSciWrapper& sci, int line) {
	if( sci.hWnd() != m_hSci )
		return;
	HTREEITEM h = nullptr;
	for( int i = 0; line >= 0 && i < 1000; i++ ) { // up the fold parents
		auto it = m_lineToItem.find(line);
		if( it != m_lineToItem.end() ) {
			h = it->second;
			break;
		}
		int lineNext = line + 1; // the line before "{" alone
		if( lineNext < sci.GetLineCount() && sci.IsFoldHeader(lineNext) ) {
			it = m_lineToItem.find(lineNext);
			if( it != m_lineToItem.end() && GetLine(it->second) == line ) {
				h = it->second;
				break;
			}
		}
		line = sci.GetFoldParent(line);
	}
	for( HTREEITEM p = h ? TreeView_GetParent(m_hTree, h) : nullptr; p; p = TreeView_GetParent(m_hTree, p) )
		if( !(TreeView_GetItemState(m_hTree, p, TVIS_EXPANDED) & TVIS_EXPANDED) )
			h = p; // in a collapsed item: it is selected, it is not expanded
	if( h == TreeView_GetSelection(m_hTree) )
		return;
	m_bFilling = true; // not a navigation by the user
	if( h )
		TreeView_SelectItem(m_hTree, h); // expands the parents and scrolls to it
	else
		TreeView_SelectItem(m_hTree, nullptr);
	m_bFilling = false;
}

int COutline::GetLine(HTREEITEM h) const {
	if( !h )
		return -1;
	TVITEMW tvi{};
	tvi.hItem = h;
	tvi.mask = TVIF_PARAM;
	if( !::SendMessageW(m_hTree, TVM_GETITEMW, 0, (LPARAM)&tvi) )
		return -1;
	return (int)tvi.lParam;
}

void COutline::SyncFold(CSciWrapper& sci) {
	if( !m_bSyncFold || sci.hWnd() != m_hSci )
		return;
	bool bChanged = false;
	m_bFilling = true; // no TVN_ITEMEXPANDED back to the editor
	for( auto& it : m_headers ) {
		HTREEITEM h = it.first;
		int line = it.second;
		if( !TreeView_GetChild(m_hTree, h) || !sci.IsFoldHeader(line) )
			continue; // nothing to expand, or the file is changed and the tree is not rebuilt yet
		bool bExpanded = sci.GetFoldExpanded(line);
		if( bExpanded == ((TreeView_GetItemState(m_hTree, h, TVIS_EXPANDED) & TVIS_EXPANDED) != 0) )
			continue;
		if( !bChanged )
			::SendMessage(m_hTree, WM_SETREDRAW, FALSE, 0);
		bChanged = true;
		TreeView_Expand(m_hTree, h, bExpanded ? TVE_EXPAND : TVE_COLLAPSE);
	}
	m_bFilling = false;
	if( bChanged ) {
		::SendMessage(m_hTree, WM_SETREDRAW, TRUE, 0);
		InvalidateRect(m_hTree, nullptr, TRUE);
	}
}

void COutline::onItemExpanded(const NMTREEVIEWW* p, CSciWrapper& sci) {
	if( m_bFilling || sci.hWnd() != m_hSci )
		return;
	if( !m_bSyncFold ) { // only the tree
		if( GetKeyState(VK_SHIFT) < 0 ) {
			m_bFilling = true;
			expandChildren(p->itemNew.hItem, (p->action & TVE_EXPAND) != 0);
			m_bFilling = false;
		}
		return;
	}
	auto it = m_headers.find(p->itemNew.hItem);
	if( it == m_headers.end() || !sci.IsFoldHeader(it->second) )
		return;
	bool bExpand = (p->action & TVE_EXPAND) != 0;
	if( GetKeyState(VK_SHIFT) < 0 ) // as Shift + click in the fold margin: the children too; SyncFold() shows them
		sci.doFoldChild(it->second, false, !bExpand, bExpand);
	else
	if( sci.GetFoldExpanded(it->second) != bExpand )
		sci.ToggleFold(it->second);
}

LRESULT COutline::onCustomDraw(NMTVCUSTOMDRAW* pCD) {
	switch( pCD->nmcd.dwDrawStage ) {
	case CDDS_PREPAINT:
		return CDRF_NOTIFYITEMDRAW;
	case CDDS_ITEMPOSTPAINT: { // over the text drawn by the tree
		auto h = (HTREEITEM)pCD->nmcd.dwItemSpec;
		auto it = m_styled.find(h);
		if( it != m_styled.end() )
			drawStyled(pCD, it->second);
		else
		if( isSelected(h) ) // without the styles: one run in the color of the tree
			drawStyled(pCD, vector<CRun>{{(int)ItemText(h).size(), (COLORREF)-1, 0, false, 0}});
		return CDRF_DODEFAULT;
	}
	case CDDS_ITEMPREPAINT: { // the styled items and the selected one: drawn over the tree's text
		auto h = (HTREEITEM)pCD->nmcd.dwItemSpec;
		return isSelected(h) || m_styled.contains(h) ? CDRF_NOTIFYPOSTPAINT : CDRF_DODEFAULT;
	}
	}
	return CDRF_DODEFAULT;
}

void a2w(const char *sz, wchar_t *wsz, int cchMax) {
	int n = MultiByteToWideChar(CP_ACP, 0, sz, -1, wsz, cchMax);
	if (!n) wsz[0] = 0;
}

void COutline::onGetInfoTip(NMHDR* pNMHdr) const {
	auto* p = (NMTVGETINFOTIPW*)pNMHdr; // hItem, pszText, cchTextMax: the same in the A and W structures
	int n = 0;
	for( HTREEITEM c = TreeView_GetChild(m_hTree, p->hItem); c; c = TreeView_GetNextSibling(m_hTree, c) )
		n++;
	if( n <= 0 || !p->pszText || p->cchTextMax <= 0 )
		return;
	char buf[64];
	sprintf_s(buf, "%d %s", n, n == 1 ? "child" : "children");
	if( p->hdr.code == TVN_GETINFOTIPW )
		a2w( buf, p->pszText, p->cchTextMax );
	else {
		auto* pA = (NMTVGETINFOTIPA*)pNMHdr;
		strncpy_s(pA->pszText, pA->cchTextMax, buf, _TRUNCATE);
	}
}

void COutline::InvalidateRow(HTREEITEM h) const {
	RECT r{};
	if( h && TreeView_GetItemRect(m_hTree, h, &r, FALSE) ) { // FALSE: the whole line of the item
		RECT rc;
		::GetClientRect(m_hTree, &rc);
		r.left = rc.left;
		r.right = rc.right;
		InvalidateRect(m_hTree, &r, FALSE);
	}
}

COLORREF COutline::treeBack() const {
	COLORREF clr = TreeView_GetBkColor(m_hTree);
	return clr == (COLORREF)-1 ? GetSysColor(COLOR_WINDOW) : clr;
}

void COutline::PopupPoint(int &x, int &y) const {
	CRect r;
	auto h = TreeView_GetSelection(m_hTree);
	if (!h || !TreeView_GetItemRect(m_hTree, h, &r, TRUE))
		r = CRect(0, 0, 0, 0);
	POINT pt = {r.left, r.bottom};
	::ClientToScreen(m_hTree, &pt);
	x = pt.x;
	y = pt.y;
}

// the text of the item by the runs: the colors, the backgrounds and the fonts of the editor;
// the selected item as the selected cell of the table: its row tinted, its text on the selection color
// (strong with one readable text color if the tree has the focus, else light with the colors of the editor)
void COutline::drawStyled(const NMTVCUSTOMDRAW* pCD, const vector<CRun>& runs) const {
	auto h = (HTREEITEM)pCD->nmcd.dwItemSpec;
	CRect r;
	if( !TreeView_GetItemRect(m_hTree, h, &r, TRUE) )
		return;
	CRect rc;
	::GetClientRect(m_hTree, &rc);
	r.right = rc.right; // a bold run is wider than the text of the tree
	bool bSel = isSelected(h);
	bool bFocus = ::GetFocus() == m_hTree;
	COLORREF clrBack = treeBack(); // the selection is only behind the text, not the whole row
	COLORREF clrText = TreeView_GetTextColor(m_hTree);
	if( clrText == (COLORREF)-1 )
		clrText = GetSysColor(COLOR_WINDOWTEXT);
	COLORREF clrSelBack = g_theme.selBack(bFocus);
	COLORREF clrSelText = g_theme.selText();

	HDC hDC = pCD->nmcd.hdc;
	SetBkColor(hDC, clrBack);
	ExtTextOutW(hDC, 0, 0, ETO_OPAQUE, &r, nullptr, 0, nullptr); // the text of the tree is erased
	wstring ws = ItemText(h);
	HGDIOBJ hOld = SelectObject(hDC, m_fonts.hFont);
	int pad = 2 * GetSystemMetrics(SM_CXBORDER); // as the tree
	int x = r.left + pad;
	if( bSel ) { // the selection starts at the left of the text, as the tree draws it
		CRect rl(r.left, r.top, x, r.bottom);
		SetBkColor(hDC, clrSelBack);
		ExtTextOutW(hDC, 0, 0, ETO_OPAQUE, &rl, nullptr, 0, nullptr);
	}
	int pos = 0;
	for( const CRun& run : runs ) {
		if( pos + run.len > (int)ws.size() )
			break;
		SelectObject(hDC, m_fonts.font(run.font));
		SIZE size{};
		GetTextExtentPoint32W(hDC, ws.c_str() + pos, run.len, &size);
		CRect rr(x, r.top, x + size.cx, r.bottom);
		if( bSel ) {
			SetBkColor(hDC, clrSelBack);
			SetTextColor(hDC, bFocus ? clrSelText : run.fore == (COLORREF)-1 ? clrText : run.fore);
		} else {
			SetBkColor(hDC, run.bBack ? run.back : clrBack);
			SetTextColor(hDC, run.fore == (COLORREF)-1 ? clrText : run.fore);
		}
		ExtTextOutW(hDC, x, r.top + (r.height() - size.cy) / 2, ETO_OPAQUE, &rr, ws.c_str() + pos, run.len, nullptr);
		x += size.cx;
		pos += run.len;
	}
	if( bSel ) { // and ends at the right of it
		CRect rr(x, r.top, x + pad, r.bottom);
		SetBkColor(hDC, clrSelBack);
		ExtTextOutW(hDC, 0, 0, ETO_OPAQUE, &rr, nullptr, 0, nullptr);
	}
	SelectObject(hDC, hOld);
}
