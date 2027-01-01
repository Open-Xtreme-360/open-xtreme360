// The launcher's own screens, drawn by tools/screens.sh.
const PICTURES = import.meta.glob('../../docs/screens/**/*.png', { eager: true, query: '?url', import: 'default' })

export const screen = (name, language) => PICTURES[`../../docs/screens/${language === 'en' ? '' : `${language}/`}${name}.png`]
