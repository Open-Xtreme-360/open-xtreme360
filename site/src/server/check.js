// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher's own rules (src/core/game_server.cpp), to say what's wrong with a list before the console ignores it.
// Each problem is a key of the page's texts and where it is.
export const BLOCK = 4 * 1024 * 1024
const FILE_MAX = 0xffffffff
const TEXT_MAX = 200
const KINDS = ['00000002', '00004000', '00005000', '00007000', '000D0000']

const bytes = (text) => new TextEncoder().encode(text).length
const isText = (value) => typeof value === 'string' && value !== '' && bytes(value) <= TEXT_MAX
const isSize = (value, most) => typeof value === 'number' && value >= 0 && value <= most
const isName = (name) => !name.startsWith(' ') && name !== '' && /[^ .]$/.test(name) && name.length <= 42 && /^[ -~]+$/.test(name) && !/[<>:"/\\|?*+,;=]/.test(name)

function isGamePath(path) {
  const parts = typeof path === 'string' ? path.split('/') : []
  if (parts.length < 3 || !parts.every(isName)) return false
  if (parts[0] === 'Games' || parts[0] === 'Roms') return true
  return parts[0] === 'Content' && parts.length >= 5 && parts[1] === '0'.repeat(16) && /^[0-9A-F]{8}$/.test(parts[2]) && KINDS.includes(parts[3])
}

function checkIndex(index) {
  const problems = []
  index.games.forEach((game, i) => {
    const where = game?.name || `games[${i}]`
    if (!isText(game?.name)) problems.push(['badName', where])
    if (typeof game?.id !== 'string' || !isName(game.id)) problems.push(['badId', where])
    if (!isSize(game?.size ?? 0, 1e13)) problems.push(['badSize', where])
    if (!isText(game?.files) || /\/\/|\.\./.test(game.files)) problems.push(['badFiles', where])
  })
  const ids = index.games.map((game) => game?.id)
  for (const id of new Set(ids.filter((one, i) => ids.indexOf(one) !== i))) problems.push(['sameId', String(id)])
  return { kind: 'index', count: index.games.length, problems }
}

function checkFiles(list) {
  const problems = []
  if (list.block !== BLOCK) problems.push(['badBlock', String(list.block)])
  if (!list.files.length) problems.push(['noFiles', 'files'])
  list.files.forEach((file, i) => {
    const where = file?.path || `files[${i}]`
    if (!isGamePath(file?.path)) problems.push(['badPath', where])
    if (!isSize(file?.size, FILE_MAX)) return problems.push(['badSize', where])
    const blocks = Array.isArray(file.blocks) ? file.blocks : []
    if (blocks.length !== Math.ceil(file.size / BLOCK)) problems.push(['badCount', where])
    if (!blocks.every((block) => /^[0-9a-f]{64}$/.test(block))) problems.push(['badHash', where])
  })
  return { kind: 'files', count: list.files.length, problems }
}

export function check(text) {
  let json
  try {
    json = JSON.parse(text)
  } catch {
    return { problems: [['notJson', '']] }
  }
  if (Array.isArray(json?.files)) return checkFiles(json)
  if (json?.format !== 'xtreme360-games-1' || !Array.isArray(json.games)) return { problems: [['notFormat', '']] }
  return checkIndex(json)
}
