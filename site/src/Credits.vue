<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
import { CREDITS } from './credits'

defineProps({ t: { type: Object, required: true } })
const repos = CREDITS.map((path) => [path, ...path.split('/')])
</script>

<template>
  <section class="credits">
    <h2>{{ t.creditsTitle }}</h2>
    <ul>
      <li v-for="[path, owner, name] in repos" :key="path"><a :href="`https://github.com/${path}`">{{ name }} <small>{{ owner }}</small></a></li>
    </ul>
  </section>
</template>
