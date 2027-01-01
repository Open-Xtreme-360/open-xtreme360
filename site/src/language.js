// SPDX-License-Identifier: GPL-3.0-or-later
import { computed, ref, watch, watchEffect } from 'vue'

function firstLanguage(texts) {
  try {
    const saved = localStorage.getItem('language')
    if (saved in texts) return saved
  } catch { /* storage can be off */ }
  return navigator.language.toLowerCase().startsWith('pt') ? 'pt-BR' : 'en'
}

// The visitor's language, kept from one page to the next, and the page's texts in it.
export function useLanguage(texts) {
  const language = ref(firstLanguage(texts))
  const t = computed(() => texts[language.value])
  watchEffect(() => {
    document.documentElement.lang = language.value
    document.title = t.value.title
  })
  watch(language, (chosen) => {
    try {
      localStorage.setItem('language', chosen)
    } catch { /* storage can be off */ }
  })
  return { language, t }
}
