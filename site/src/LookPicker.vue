<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
import { ACCENTS, GROUNDS } from './looks'

defineProps({ t: { type: Object, required: true } })
const accent = defineModel('accent', { type: Number })
const ground = defineModel('ground', { type: Number })
</script>

<template>
  <div class="picker">
    <fieldset>
      <legend>{{ t.look.accent }}</legend>
      <label v-for="(color, i) in ACCENTS" :key="color" class="accent" :style="{ '--swatch': color }" :title="t.accents[i]">
        <input v-model="accent" type="radio" name="accent" :value="i" :aria-label="t.accents[i]">
      </label>
    </fieldset>
    <fieldset>
      <legend>{{ t.look.ground }}</legend>
      <label v-for="({ top, bottom }, i) in GROUNDS" :key="top" class="ground"
        :style="{ '--swatch': `linear-gradient(${top}, ${bottom})` }" :title="t.grounds[i]">
        <input v-model="ground" type="radio" name="ground" :value="i" :aria-label="t.grounds[i]">
      </label>
    </fieldset>
  </div>
</template>
