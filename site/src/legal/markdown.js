// SPDX-License-Identifier: GPL-3.0-or-later
const inline = (text) => text
  .replace(/[&<>]/g, (sign) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' })[sign])
  .replace(/\*\*(.+?)\*\*/g, '<strong>$1</strong>')
  .replace(/`(.+?)`/g, '<code>$1</code>')
  .replace(/\[(.+?)\]\((https:[^)"]+)\)/g, '<a href="$2">$1</a>')

// The little of Markdown that docs/legal.md and docs/termos.md use: headings, lists and paragraphs of one line each.
export const html = (markdown) => markdown.trim().split(/\n{2,}/).map((block) => {
  const [, marks, heading] = block.match(/^(#+) (.+)$/) ?? []
  if (heading) return `<h${marks.length}>${inline(heading)}</h${marks.length}>`
  if (block.startsWith('- ')) return `<ul>${block.split('\n').map((line) => `<li>${inline(line.slice(2))}</li>`).join('')}</ul>`
  return `<p>${inline(block)}</p>`
}).join('')
