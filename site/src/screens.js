// Pictures of a real console, put there by tools/screens.py.
const PICTURES = import.meta.glob('../../docs/screens/**/*.png', { eager: true, query: '?url', import: 'default' })

export const screen = (name, language) => PICTURES[`../../docs/screens/${language === 'en' ? '' : `${language}/`}${name}.png`]
