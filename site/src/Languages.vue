<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
const language = defineModel({ type: String, required: true })
const NAMES = { en: 'English', 'pt-BR': 'Português' }
</script>

<template>
  <span class="languages">
    <button v-for="(name, code) in NAMES" :key="code" type="button" :lang="code" :aria-label="name" :aria-pressed="language === code"
      @click="language = code">{{ code.slice(0, 2).toUpperCase() }}</button>
  </span>
</template>
