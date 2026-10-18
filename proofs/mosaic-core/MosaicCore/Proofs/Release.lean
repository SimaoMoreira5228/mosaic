import MosaicCore.Proofs.Reach
import MosaicCore.Proofs.Invariant

namespace MosaicCore

def NoRefs (c : Config) : Prop :=
  (∀ y a v, c.env.lookup y = some a → c.mem a = some v → v.refs = []) ∧
    (c.result.map Val.refs).getD [] = []

def Val.isRef : Val → Bool
  | .sharedRef _ => true
  | .mutRef _ => true
  | _ => false

def OwnsList (m : Mem) : List Val → Cnt → Prop
  | [], n => n = 0
  | v :: vs, n =>
    (∃ t n1 n2, Owns m t v n1 ∧ OwnsList m vs n2 ∧ n = n1 + n2) ∨
      (v.isRef = true ∧ OwnsList m vs n)

theorem OwnsList.frame {m m' : Mem} :
    ∀ {vs : List Val} {n : Cnt}, OwnsList m vs n → (∀ b, 0 < n b → m' b = m b) →
      OwnsList m' vs n
  | [], n, h, _ => h
  | v :: vs, n, h, hm => by
    rcases h with ⟨t, n1, n2, h1, h2, hsum⟩ | ⟨hv, h2⟩
    · subst hsum
      exact Or.inl ⟨t, n1, n2, Owns.frame h1 (fun b hb => hm b (by simp; omega)),
        OwnsList.frame h2 (fun b hb => hm b (by simp; omega)), rfl⟩
    · exact Or.inr ⟨hv, OwnsList.frame h2 hm⟩

theorem Mem.erase_zero (m : Mem) : m.erase 0 = m := by
  funext a
  simp

theorem Mem.erase_erase (m : Mem) (n1 n2 : Cnt) : (m.erase n1).erase n2 = m.erase (n1 + n2) := by
  funext a
  simp only [Mem.erase_apply, Cnt.add_apply]
  by_cases h1 : 0 < n1 a <;> by_cases h2 : 0 < n2 a <;> simp [h1, h2] <;> omega

theorem Mem.erase_set_none (m : Mem) (n : Cnt) (a : Addr) :
    (m.erase n).set a none = m.erase (Cnt.one a + n) := by
  funext b
  simp only [Mem.set_apply, Mem.erase_apply, Cnt.add_apply, Cnt.one_apply]
  by_cases hb : b = a <;> by_cases h : 0 < n b <;> simp [hb, h]

theorem NoRefs.of_mem {c c' : Config} (h : NoRefs c)
    (hm : ∀ a v, c'.mem a = some v → c.mem a = some v) (he : c'.env = c.env)
    (hr : c'.result = c.result) : NoRefs c' := by
  refine ⟨fun y a v hl hv => h.1 y a v (by rw [← he]; exact hl) (hm a v hv), ?_⟩
  rw [hr]
  exact h.2

theorem NoRefs.withKs {c : Config} (h : NoRefs c) (ks : List Task) : NoRefs (c.withKs ks) := h

theorem NoRefs.erase {c : Config} (h : NoRefs c) (n : Cnt) : NoRefs (c.withMem (c.mem.erase n)) :=
  h.of_mem (fun a v hv => by
    simp only [Config.withMem_mem, Mem.erase_apply] at hv
    split at hv
    · simp at hv
    · exact hv) rfl rfl

theorem NoRefs.set_none {c : Config} (h : NoRefs c) (a : Addr) :
    NoRefs (c.withMem (c.mem.set a none)) :=
  h.of_mem (fun b v hv => by
    simp only [Config.withMem_mem, Mem.set_apply] at hv
    split at hv
    · simp at hv
    · exact hv) rfl rfl

theorem liveRefs_nil {c : Config} (h : NoRefs c) (ex : Option Var) (later : List Var) :
    c.liveRefs ex later = [] := by
  simp only [Config.liveRefs, List.append_eq_nil_iff]
  refine ⟨?_, h.2⟩
  rw [List.flatMap_eq_nil_iff]
  intro y _
  cases hl : c.env.lookup y with
  | none => simp [hl]
  | some a =>
    cases hm : c.mem a with
    | none => simp [hl, hm]
    | some v => simpa [hl, hm] using h.1 y a v hl hm

theorem conflicts_nil (access : Mode) (target : Ref) : conflicts [] access target = false := by
  simp [conflicts]

theorem releaseCell_ok {c : Config} (h : NoRefs c) (a : Addr) {w : Val} (hw : c.mem a = some w) :
    releaseCell c a = some (c.withMem (c.mem.set a none)) := by
  simp [releaseCell, hw, liveRefs_nil h, conflicts_nil, ensure, Config.withMem]

theorem erase_free_step (sigs : List Sig) {c : Config} (h : NoRefs c) (rest : List Task) (a : Addr)
    {w : Val} (hw : c.mem a = some w) (n : Cnt) (hn : n a = 0) :
    Reaches sigs ((c.withMem (c.mem.erase n)).withKs (Task.freeCell a :: rest))
      ((c.withMem (c.mem.erase (Cnt.one a + n))).withKs rest) := by
  refine Reaches.single ?_
  rw [step_freeCell]
  have hn' := (h.erase n).withKs rest
  have hwa : ((c.withMem (c.mem.erase n)).withKs rest).mem a = some w := by
    simp [hn, hw]
  rw [releaseCell_ok hn' a hwa]
  simp [Mem.erase_set_none, Config.withKs, Config.withMem]

theorem drop_ok (sigs : List Sig) (t : Ty) :
    ∀ (v : Val) (n : Cnt) (c : Config) (rest : List Task),
      Owns c.mem t v n → NoRefs c → (∀ b, n b ≤ 1) → ¬ t.hasLinear = true →
      Reaches sigs (c.withKs (Task.dropVal v :: rest))
        ((c.withMem (c.mem.erase n)).withKs rest) := by
  induction t with
  | unit =>
    intro v n c rest h _ _ _
    cases h
    rw [Mem.erase_zero]
    exact Reaches.single (step_dropVal_plain c rest Val.unit (by simp) (by simp) (by simp))
  | int =>
    intro v n c rest h _ _ _
    cases h
    rw [Mem.erase_zero]
    exact Reaches.single (step_dropVal_plain c rest _ (by simp) (by simp) (by simp))
  | lin =>
    intro v n c rest h _ _ hl
    simp [Ty.hasLinear] at hl
  | sharedRef t => intro v n c rest h; cases h
  | mutRef t => intro v n c rest h; cases h
  | box t ih =>
    intro v n c rest h hn hle hl
    cases h with
    | box a _ w nin total hw hin htot =>
      subst htot
      have ha : nin a = 0 := by have := hle a; simp at this; omega
      have hl' : ¬ t.hasLinear = true := by simpa [Ty.hasLinear] using hl
      refine Reaches.step (step_dropVal_box c rest a w hw) ?_
      have h1 := ih w nin c (Task.freeCell a :: rest) hin hn
        (fun b => by have := hle b; simp at this; omega) hl'
      refine Reaches.trans h1 ?_
      exact erase_free_step sigs hn rest a hw nin ha
  | pair l r ihl ihr =>
    intro v n c rest h hn hle hl
    cases h with
    | pair _ _ v1 v2 n1 n2 total h1 h2 htot =>
      subst htot
      have hl1 : ¬ l.hasLinear = true := by
        intro hh; apply hl; simp [Ty.hasLinear, hh]
      have hl2 : ¬ r.hasLinear = true := by
        intro hh; apply hl; simp [Ty.hasLinear, hh]
      refine Reaches.step (step_dropVal_pair c rest v1 v2) ?_
      have hA := ihl v1 n1 c (Task.dropVal v2 :: rest) h1 hn
        (fun b => by have := hle b; simp at this; omega) hl1
      refine Reaches.trans hA ?_
      have h2' : Owns (c.withMem (c.mem.erase n1)).mem r v2 n2 :=
        Owns.frame h2 (fun b hb => by
          have := hle b
          simp at this
          simp [Mem.erase_apply]
          omega)
      have hB := ihr v2 n2 (c.withMem (c.mem.erase n1)) rest h2' (hn.erase n1)
        (fun b => by have := hle b; simp at this; omega) hl2
      simpa [Mem.erase_erase, Config.withMem_withKs] using hB
  | enum l r ihl ihr =>
    intro v n c rest h hn hle hl
    cases h with
    | enumLeft _ _ pv _ hpayload =>
      have hl' : ¬ l.hasLinear = true := fun hh => hl (by simp [Ty.hasLinear, hh])
      exact Reaches.step (step_dropVal_variant c rest false pv)
        (ihl pv n c rest hpayload hn hle hl')
    | enumRight _ _ pv _ hpayload =>
      have hl' : ¬ r.hasLinear = true := fun hh => hl (by simp [Ty.hasLinear, hh])
      exact Reaches.step (step_dropVal_variant c rest true pv)
        (ihr pv n c rest hpayload hn hle hl')

theorem consume_ok (sigs : List Sig) (t : Ty) :
    ∀ (v : Val) (n : Cnt) (c : Config) (rest : List Task),
      Owns c.mem t v n → NoRefs c → (∀ b, n b ≤ 1) →
      Reaches sigs (c.withKs (Task.consumeVal v :: rest))
        ((c.withMem (c.mem.erase n)).withKs rest) := by
  induction t with
  | unit =>
    intro v n c rest h _ _
    cases h
    rw [Mem.erase_zero]
    exact Reaches.single (step_consumeVal_plain c rest Val.unit (by simp) (by simp) (by simp) (by simp))
  | int =>
    intro v n c rest h _ _
    cases h
    rw [Mem.erase_zero]
    exact Reaches.single (step_consumeVal_plain c rest _ (by simp) (by simp) (by simp) (by simp))
  | lin =>
    intro v n c rest h hn hle
    cases h with
    | lin a ha =>
      refine Reaches.step (step_consumeVal_res c rest a) ?_
      have := erase_free_step sigs hn rest a ha 0 rfl
      rw [Mem.erase_zero] at this
      simpa [Cnt.add_zero] using this
  | sharedRef t => intro v n c rest h; cases h
  | mutRef t => intro v n c rest h; cases h
  | box t ih =>
    intro v n c rest h hn hle
    cases h with
    | box a _ w nin total hw hin htot =>
      subst htot
      have ha : nin a = 0 := by have := hle a; simp at this; omega
      refine Reaches.step (step_consumeVal_box c rest a w hw) ?_
      have h1 := ih w nin c (Task.freeCell a :: rest) hin hn
        (fun b => by have := hle b; simp at this; omega)
      refine Reaches.trans h1 ?_
      exact erase_free_step sigs hn rest a hw nin ha
  | pair l r ihl ihr =>
    intro v n c rest h hn hle
    cases h with
    | pair _ _ v1 v2 n1 n2 total h1 h2 htot =>
      subst htot
      refine Reaches.step (step_consumeVal_pair c rest v1 v2) ?_
      have hA := ihl v1 n1 c (Task.consumeVal v2 :: rest) h1 hn
        (fun b => by have := hle b; simp at this; omega)
      refine Reaches.trans hA ?_
      have h2' : Owns (c.withMem (c.mem.erase n1)).mem r v2 n2 :=
        Owns.frame h2 (fun b hb => by
          have := hle b
          simp at this
          simp [Mem.erase_apply]
          omega)
      have hB := ihr v2 n2 (c.withMem (c.mem.erase n1)) rest h2' (hn.erase n1)
        (fun b => by have := hle b; simp at this; omega)
      simpa [Mem.erase_erase, Config.withMem_withKs] using hB
  | enum l r ihl ihr =>
    intro v n c rest h hn hle
    cases h with
    | enumLeft _ _ pv _ hpayload =>
      exact Reaches.step (step_consumeVal_variant c rest false pv)
        (ihl pv n c rest hpayload hn hle)
    | enumRight _ _ pv _ hpayload =>
      exact Reaches.step (step_consumeVal_variant c rest true pv)
        (ihr pv n c rest hpayload hn hle)

theorem consume_list_ok (sigs : List Sig) :
    ∀ (vs : List Val) (n : Cnt) (c : Config) (rest : List Task),
      OwnsList c.mem vs n → NoRefs c → (∀ b, n b ≤ 1) →
      Reaches sigs (c.withKs (vs.map Task.consumeVal ++ rest))
        ((c.withMem (c.mem.erase n)).withKs rest)
  | [], n, c, rest, h, _, _ => by
    simp only [OwnsList] at h
    subst h
    rw [Mem.erase_zero]
    simpa using Reaches.refl (c.withKs rest)
  | v :: vs, n, c, rest, h, hn, hle => by
    rcases h with ⟨t, n1, n2, h1, h2, hsum⟩ | ⟨hv, h2⟩
    rotate_left
    · have hstep : step sigs (c.withKs (Task.consumeVal v :: (vs.map Task.consumeVal ++ rest))) =
          some (c.withKs (vs.map Task.consumeVal ++ rest)) := by
        cases v <;> simp_all [Val.isRef, step, Config.withKs]
      have hB := consume_list_ok sigs vs n c rest h2 hn hle
      exact Reaches.step hstep (by simpa using hB)
    subst hsum
    have hA := consume_ok sigs t v n1 c (vs.map Task.consumeVal ++ rest) h1 hn
      (fun b => by have := hle b; simp at this; omega)
    refine Reaches.trans (by simpa using hA) ?_
    have h2' : OwnsList (c.withMem (c.mem.erase n1)).mem vs n2 :=
      OwnsList.frame h2 (fun b hb => by
        have := hle b
        simp at this
        simp [Mem.erase_apply]
        omega)
    have hB := consume_list_ok sigs vs n2 (c.withMem (c.mem.erase n1)) rest h2' (hn.erase n1)
      (fun b => by have := hle b; simp at this; omega)
    simpa [Mem.erase_erase, Config.withMem_withKs] using hB

end MosaicCore
