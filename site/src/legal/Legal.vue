<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
import Languages from '../Languages.vue'
import { useLanguage } from '../language'
import { html } from './markdown'
import en from '../../../docs/legal.md?raw'
import pt from '../../../docs/termos.md?raw'

const HOME = import.meta.env.BASE_URL
const { language, t } = useLanguage({
  en: { title: 'Terms and privacy of Xtreme360', page: html(en) },
  'pt-BR': { title: 'Termos e privacidade do Xtreme360', page: html(pt) },
})
</script>

<template>
  <header class="top">
    <a class="name" :href="HOME">Xtreme360</a>
    <nav>
      <a href="https://github.com/Open-Xtreme-360/open-xtreme360">GitHub</a>
      <Languages v-model="language" />
    </nav>
  </header>
  <!-- Only the project's own two files. -->
  <main class="legal" v-html="t.page" />
</template>
