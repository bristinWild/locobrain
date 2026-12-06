// Tests for src/qml/markdown.js (the safe Markdown used for answers).
// Run: node tests/markdown.test.js
const fs = require('fs'), path = require('path')
const src = fs.readFileSync(path.join(__dirname, '..', 'src', 'qml', 'markdown.js'), 'utf8').replace(/^\.pragma library\s*/, '')
const md = new Function(src + '\nreturn { render, inline, escapeHtml }')()
let fails = 0
function ok(c, what) { console.log((c ? "ok   " : "FAIL ") + what); if (!c) fails++ }
const html = s => md.render(s).filter(x => x.kind === "text").map(x => x.html).join("")
// safety
ok(!/<img/i.test(html('![cat](https://evil.example/p.png)')), "no <img> for markdown images")
ok(html('![cat](https://evil.example/p.png)').includes('[image: cat]'), "image becomes a label")
ok(!/<script/i.test(html('<script>alert(1)</script>')) && html('<script>').includes('&lt;script&gt;'), "raw HTML escaped")
ok(!/<img/i.test(html('<img src=https://x/y.png>')), "raw <img> escaped")
ok(!html('[x](javascript:alert(1))').includes('href'), "javascript: link dropped")
ok(!html('[x](file:///etc/passwd)').includes('href'), "file: link dropped")
ok(html('[site](https://logos.co)').includes('href="https://logos.co"'), "https link kept")
ok(!html('[a](https://x.y/"onmouseover=1)').includes('"onmouseover'), "quote in URL can't break the attribute")
ok(html('`<b>x</b>`').includes('&lt;b&gt;x&lt;/b&gt;') && !html('`<b>x</b>`').includes('<b>x</b>'), "code span stays literal")
ok(html('**`a*b*c`**').includes('a*b*c'), "emphasis doesn't eat code")
// structure
ok(html('# Title').includes('font-size:20px'), "heading")
ok(html('- a\n- b').match(/<li>/g).length === 2 && html('- a\n- b').startsWith('<ul'), "bullet list")
ok(html('1. a\n2. b').startsWith('<ol'), "numbered list")
ok((html('- a\n  - b\n- c').match(/<ul/g) || []).length === 2, "nested list")
ok(html('**bold** and *it* and ~~s~~').includes('<b>bold</b>') && html('*it*').includes('<i>it</i>') && html('~~s~~').includes('<s>s</s>'), "emphasis")
ok(!html('snake_case_name').includes('<i>'), "underscores inside words aren't italic")
ok(html('a\nb').includes('a<br/>b'), "line break kept")
ok(html('| A | B |\n|---|---|\n| 1 | 2 |').includes('<table') && html('| A | B |\n|---|---|\n| 1 | 2 |').includes('<td>2</td>'), "table")
ok(html('> quote').includes('margin-left:12px'), "quote")
ok(html('---').includes('<hr/>'), "rule")
// code fences
let s = md.render('Run:\n```bash\ngit tag v1 && echo "<ok>"\n```\nDone.')
ok(s.length === 3 && s[1].kind === "code" && s[1].lang === "bash" && s[1].code === 'git tag v1 && echo "<ok>"', "fenced code as its own segment, literal")
s = md.render('```python\nprint(1)\nprint(2')
ok(s.length === 1 && s[0].kind === "code" && s[0].open && s[0].code === 'print(1)\nprint(2', "unclosed fence while streaming is code")
ok(md.render('').length === 0, "empty answer, no segments")
ok(html('Hello! How can I help you today?') === '<p style="margin-top:0px; margin-bottom:8px">Hello! How can I help you today?</p>', "plain sentence")
console.log(fails ? fails + " FAILED" : "markdown: all passed"); process.exit(fails ? 1 : 0)
