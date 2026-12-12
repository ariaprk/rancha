// Flattens 7.css's nested-CSS sources (no Sass features used) into plain CSS (see THIRD_PARTY.md),
// scopes every rule under the Windows 7 theme, and inlines url() assets as data URIs.
import fs from 'node:fs'
import path from 'node:path'

const [, , srcDir, outFile, scope] = process.argv
const ROOT = scope // e.g. :root[data-theme='win7like']

function readAll(file, seen = new Set()) {
  const full = path.resolve(file)
  if (seen.has(full)) return ''
  seen.add(full)
  let text = fs.readFileSync(full, 'utf8')
  text = text.replace(/@import\s+"([^"]+)";/g, (_, f) => readAll(path.join(path.dirname(full), f), seen))
  return text
}

function stripComments(s) { return s.replace(/\/\*[\s\S]*?\*\//g, '') }

// parse into nodes: {sel, children, decls[]}
function parse(s) {
  let i = 0
  function block() {
    const node = { decls: [], kids: [] }
    let buf = ''
    let depthParen = 0
    let quote = ''
    while (i < s.length) {
      const c = s[i]
      if (quote) { buf += c; if (c === quote) quote = ''; i++; continue }
      if (c === '"' || c === "'") { quote = c; buf += c; i++; continue }
      if (c === '(') depthParen++
      if (c === ')') depthParen--
      if (depthParen === 0 && c === '{') {
        i++
        const kid = block()
        kid.sel = buf.trim()
        node.kids.push({ order: node.decls.length + node.kids.length, ...kid })
        buf = ''
        continue
      }
      if (depthParen === 0 && c === ';') { if (buf.trim()) node.decls.push(buf.trim()); buf = ''; i++; continue }
      if (depthParen === 0 && c === '}') { if (buf.trim()) node.decls.push(buf.trim()); i++; return node }
      buf += c; i++
    }
    if (buf.trim()) node.decls.push(buf.trim())
    return node
  }
  return block()
}

function splitSel(sel) {
  const out = []; let d = 0; let cur = ''
  for (const c of sel) {
    if (c === '(' || c === '[') d++
    if (c === ')' || c === ']') d--
    if (c === ',' && d === 0) { out.push(cur.trim()); cur = ''; continue }
    cur += c
  }
  if (cur.trim()) out.push(cur.trim())
  return out
}

const rules = []
function emit(node, parents, atStack) {
  const sels = node.sel === undefined ? null : node.sel
  let myList = parents
  if (sels !== null) {
    if (sels.startsWith('@keyframes')) {
      rules.push({ at: [], keyframes: sels, node })
      return
    }
    if (sels.startsWith('@')) { // @media etc.
      atStack = [...atStack, sels]
      myList = parents
    } else {
      const list = splitSel(sels)
      myList = []
      for (const child of list) {
        if (parents.length === 0) myList.push(child)
        else for (const p of parents) myList.push(child.includes('&') ? child.replaceAll('&', p) : p + ' ' + child)
      }
    }
  }
  // Declarations of this node are emitted before its children (matches CSS nesting semantic for earlier decls)
  if (node.decls.length && myList.length) rules.push({ sels: myList, decls: node.decls, at: atStack })
  for (const k of node.kids) emit(k, myList, atStack)
}

const base = stripComments(readAll(path.join(srcDir, 'index.scss')))
const tree = parse(base)
emit(tree, [], [])

const scoped = new Set()
function scopeSel(sel) {
  if (sel === ':root') return ROOT
  const s = sel.replace(/^:root\b/, '')
  if (sel.startsWith(':root')) return ROOT + s
  // :where keeps 7.css at the lowest specificity, so the app's own classes can override it.
  // Bare <button> rules would restyle every button of the app (cards, tabs, icons...), so they
  // only apply inside an element that opts in with the class w7-native.
  if (/^button\b/.test(sel)) return `:where(${ROOT}) :where(.w7-native) ${sel}`
  return `:where(${ROOT}) ${sel}`
}

function inline(decl) {
  return decl.replace(/url\(\s*"?'?\.\/icon\/([^)"']+)"?'?\s*\)/g, (_, f) => {
    const p = path.join(srcDir, 'icon', f)
    const ext = path.extname(f).slice(1)
    const mime = ext === 'svg' ? 'image/svg+xml' : ext === 'png' ? 'image/png' : 'image/gif'
    const b = fs.readFileSync(p)
    scoped.add(f)
    return `url("data:${mime};base64,${b.toString('base64')}")`
  })
}

let out = ''
for (const r of rules) {
  if (r.keyframes) {
    const name = r.keyframes.replace('@keyframes', '').trim()
    out += `@keyframes w7-${name} {\n`
    for (const k of r.node.kids) out += `  ${k.sel} { ${k.decls.map(d => d.replace(/\s+/g, ' ')).join('; ')}; }\n`
    out += '}\n'
    continue
  }
  const sel = r.sels.map(scopeSel).join(',\n')
  let body = r.decls.map(d => '  ' + inline(d).replace(/\s*\n\s*/g, ' ') + ';').join('\n')
  const names = rules.filter(x => x.keyframes).map(x => x.keyframes.replace('@keyframes', '').trim())
  body = body.replace(/(animation(?:-name)?:[^;]*)/g, m => names.reduce((a, n) => a.replace(new RegExp('(^|[\\s:,])' + n + '(?=[\\s,;]|$)', 'g'), '$1w7-' + n), m))
  let block = `${sel} {\n${body}\n}\n`
  for (const a of [...r.at].reverse()) block = `${a} {\n${block}}\n`
  out += block
}
out = out.replaceAll('.has-scrollbar::', '*::')
// Reusable icon variables (caption buttons etc.)
let vars = `${ROOT} {\n`
for (const f of fs.readdirSync(path.join(srcDir, 'icon'))) {
  const ext = path.extname(f).slice(1)
  const mime = ext === 'svg' ? 'image/svg+xml' : ext === 'png' ? 'image/png' : 'image/gif'
  vars += `  --w7-icon-${f.replace(/\.[a-z]+$/, '')}: url("data:${mime};base64,${fs.readFileSync(path.join(srcDir, 'icon', f)).toString('base64')}");\n`
}
out += vars + '}\n'
fs.writeFileSync(outFile, out)
console.error('rules', rules.length, 'bytes', out.length, 'icons', [...scoped].join(','))
