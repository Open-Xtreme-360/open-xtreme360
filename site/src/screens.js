// The launcher's own screens, drawn by tools/screens.sh.
const PICTURES = import.meta.glob('../../docs/screens/**/*.png', { eager: true, query: '?url', import: 'default' })

// Those from a real console are only in English.
export const screen = (name, language) => PICTURES[`../../docs/screens/${language}/${name}.png`] ?? PICTURES[`../../docs/screens/${name}.png`]
