.pragma library
// LocoBrain's Markdown for answers: a small, safe subset rendered to Qt rich
// text, built here rather than with Text.MarkdownText, which passes raw HTML
// through and loads images from any URL in an answer.
//
//   render(markdown, colors) -> [{ kind: "text", html }, { kind: "code", lang, code }]
//
// Safety rules:
//   - every character from the answer is HTML-escaped before any tag is added;
//   - no <img> is ever produced: ![alt](url) becomes "[image: alt]";
//   - links keep only http(s) URLs, as <a href> the view copies on click
//     (it never opens them by itself);
//   - code is returned as plain text, for a code block the view draws itself.
// Supported: paragraphs, line breaks, # headings, - * + and 1. lists (nested
// by indent), > quotes, --- rules, | tables |, ``` / ~~~ fences (an unclosed
// fence while streaming is code to the end), `code`, **bold**, *italic*,
// ~~strike~~, [links](https://…).

function escapeHtml(s) {
    return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;")
}

// Inline markup on one block of text (already split from code fences).
function inline(text, c) {
    var codes = []
    // 1. code spans out of the way (their content is literal)
    var s = String(text).replace(/(`+)([^`]|[^`][\s\S]*?[^`])\1(?!`)/g, function (m, ticks, body) {
        codes.push(body.replace(/^ (.*) $/, "$1"))
        return "\u0000" + (codes.length - 1) + "\u0000"
    })
    // 2. images and links, before escaping, into placeholders too
    var links = []
    s = s.replace(/!\[([^\]]*)\]\(([^)\s]*)(?:\s+"[^"]*")?\)/g, function (m, alt) {
        links.push({ image: true, text: alt })
        return "\u0001" + (links.length - 1) + "\u0001"
    })
    s = s.replace(/\[([^\]]+)\]\(([^)\s]*)(?:\s+"[^"]*")?\)/g, function (m, label, url) {
        links.push({ image: false, text: label, url: url })
        return "\u0001" + (links.length - 1) + "\u0001"
    })
    // 3. escape everything else
    s = escapeHtml(s)
    // 4. emphasis on escaped text
    s = s.replace(/\*\*(?=\S)([\s\S]*?\S)\*\*/g, "<b>$1</b>")
         .replace(/__(?=\S)([\s\S]*?\S)__(?!\w)/g, "<b>$1</b>")
         .replace(/~~(?=\S)([\s\S]*?\S)~~/g, "<s>$1</s>")
         .replace(/(^|[^*\w])\*(?=\S)([^*]*?\S)\*(?!\*)/g, "$1<i>$2</i>")
         .replace(/(^|[^_\w])_(?=\S)([^_]*?\S)_(?!\w)/g, "$1<i>$2</i>")
    // 5. put links and code back
    s = s.replace(/\u0001(\d+)\u0001/g, function (m, i) {
        var l = links[+i]
        if (l.image) return "<span style=\"color:" + c.muted + "\">[image: " + escapeHtml(l.text || "no description") + "]</span>"
        var label = inline(l.text, c)
        if (!/^https?:\/\/[^\s"<>]+$/i.test(l.url)) return label
        return "<a href=\"" + escapeHtml(l.url) + "\" style=\"color:" + c.link + "\">" + label + "</a>"
    })
    s = s.replace(/\u0000(\d+)\u0000/g, function (m, i) {
        return "<code style=\"font-family:'" + c.mono + "'; background-color:" + c.codeBg + "\">&nbsp;" + escapeHtml(codes[+i]) + "&nbsp;</code>"
    })
    return s
}

function isTableRow(line) { return /^\s*\|.*\|\s*$/.test(line) }
function isTableRule(line) { return /^\s*\|?\s*:?-{3,}:?\s*(\|\s*:?-{3,}:?\s*)*\|?\s*$/.test(line) }
function cells(line) {
    return line.trim().replace(/^\|/, "").replace(/\|$/, "").split("|").map(function (x) { return x.trim() })
}

// Markdown text without fences → one rich-text string.
function blocks(md, c) {
    var lines = String(md).replace(/\r\n?/g, "\n").split("\n")
    var out = []
    var para = []
    var listStack = []          // [{ tag: "ul"|"ol", indent }]

    function flushPara() {
        if (!para.length) return
        out.push("<p style=\"margin-top:0px; margin-bottom:8px\">" + para.map(function (l) { return inline(l, c) }).join("<br/>") + "</p>")
        para = []
    }
    function closeLists(toIndent) {
        while (listStack.length && listStack[listStack.length - 1].indent >= toIndent) {
            out.push("</li></" + listStack.pop().tag + ">")
        }
    }

    for (var i = 0; i < lines.length; i++) {
        var line = lines[i]
        var m
        if (/^\s*$/.test(line)) { flushPara(); continue }

        // list item
        if ((m = /^(\s*)([-*+]|\d{1,3}[.)])\s+(.*)$/.exec(line)) && !/^\s*([-*_])(\s*\1){2,}\s*$/.test(line)) {
            flushPara()
            var indent = m[1].replace(/\t/g, "    ").length
            var tag = /\d/.test(m[2]) ? "ol" : "ul"
            var top = listStack.length ? listStack[listStack.length - 1] : null
            if (top && indent > top.indent) {
                listStack.push({ tag: tag, indent: indent })
                out.push("<" + tag + " style=\"margin-top:2px; margin-bottom:2px\"><li>")
            } else {
                closeLists(indent + 1)
                top = listStack.length ? listStack[listStack.length - 1] : null
                if (top && top.tag === tag) out.push("</li><li>")
                else {
                    if (top) out.push("</li></" + listStack.pop().tag + ">")
                    listStack.push({ tag: tag, indent: indent })
                    out.push("<" + tag + " style=\"margin-top:0px; margin-bottom:8px\"><li>")
                }
            }
            out.push(inline(m[3], c))
            continue
        }
        // continuation of a list item (indented text under it)
        if (listStack.length && /^\s{2,}\S/.test(line)) { out.push("<br/>" + inline(line.trim(), c)); continue }
        if (listStack.length) closeLists(0)

        // heading
        if ((m = /^\s{0,3}(#{1,6})\s+(.*?)\s*#*\s*$/.exec(line))) {
            flushPara()
            var size = [20, 18, 16, 15, 14, 14][m[1].length - 1]
            out.push("<p style=\"margin-top:6px; margin-bottom:6px; font-size:" + size + "px; font-weight:600\">" + inline(m[2], c) + "</p>")
            continue
        }
        // rule
        if (/^\s{0,3}([-*_])(\s*\1){2,}\s*$/.test(line)) { flushPara(); out.push("<hr/>"); continue }
        // quote
        if ((m = /^\s{0,3}>\s?(.*)$/.exec(line))) {
            flushPara()
            out.push("<p style=\"margin-top:0px; margin-bottom:8px; margin-left:12px; color:" + c.muted + "\">" + inline(m[1], c) + "</p>")
            continue
        }
        // table: header row, rule row, body rows
        if (isTableRow(line) && i + 1 < lines.length && isTableRule(lines[i + 1])) {
            flushPara()
            var t = "<table border=\"1\" cellspacing=\"0\" cellpadding=\"5\" style=\"border-color:" + c.border + "; margin-bottom:8px\"><tr>"
            cells(line).forEach(function (h) { t += "<th align=\"left\">" + inline(h, c) + "</th>" })
            t += "</tr>"
            i += 2
            while (i < lines.length && isTableRow(lines[i])) {
                t += "<tr>"
                cells(lines[i]).forEach(function (d) { t += "<td>" + inline(d, c) + "</td>" })
                t += "</tr>"
                i++
            }
            i--
            out.push(t + "</table>")
            continue
        }
        para.push(line.trim())
    }
    flushPara()
    closeLists(0)
    return out.join("")
}

function render(md, colors) {
    var c = colors || {}
    c.link = c.link || "#0E8443"; c.muted = c.muted || "#6B6B6B"; c.codeBg = c.codeBg || "#F2F2F2"
    c.border = c.border || "#ECECEC"; c.mono = c.mono || "JetBrains Mono"
    var text = String(md || "").replace(/\r\n?/g, "\n")
    var segs = []
    var lines = text.split("\n")
    var buf = []
    function flushText() {
        var joined = buf.join("\n")
        buf = []
        if (!joined.trim()) return
        segs.push({ kind: "text", html: blocks(joined, c) })
    }
    for (var i = 0; i < lines.length; i++) {
        var m = /^\s{0,3}(`{3,}|~{3,})\s*([\w+#.-]*)\s*$/.exec(lines[i])
        if (!m) { buf.push(lines[i]); continue }
        flushText()
        var fence = m[1], lang = m[2] || "", code = []
        i++
        while (i < lines.length && !(lines[i].trim().indexOf(fence.charAt(0).repeat(fence.length)) === 0 && /^\s*(`{3,}|~{3,})\s*$/.test(lines[i]))) { code.push(lines[i]); i++ }
        segs.push({ kind: "code", lang: lang, code: code.join("\n"), open: i >= lines.length })
    }
    flushText()
    return segs
}
