import MosaicCore.Proofs.EnvLemmas

namespace MosaicCore

theorem Val.getAt_snoc_fst : ∀ (p : List Step) (v v1 v2 : Val),
    v.getAt p = some (.pair v1 v2) → v.getAt (p ++ [Step.fst]) = some v1
  | [], v, v1, v2, h => by
    simp [Val.getAt] at h
    subst h
    simp [Val.getAt]
  | Step.fst :: p, v, v1, v2, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    exact Val.getAt_snoc_fst p _ v1 v2 h
  | Step.snd :: p, v, v1, v2, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    exact Val.getAt_snoc_fst p _ v1 v2 h

theorem Val.getAt_snoc_snd : ∀ (p : List Step) (v v1 v2 : Val),
    v.getAt p = some (.pair v1 v2) → v.getAt (p ++ [Step.snd]) = some v2
  | [], v, v1, v2, h => by
    simp [Val.getAt] at h
    subst h
    simp [Val.getAt]
  | Step.fst :: p, v, v1, v2, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    exact Val.getAt_snoc_snd p _ v1 v2 h
  | Step.snd :: p, v, v1, v2, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    exact Val.getAt_snoc_snd p _ v1 v2 h

theorem Val.setAt_snoc_fst : ∀ (p : List Step) (v v1 v2 w : Val),
    v.getAt p = some (.pair v1 v2) →
    v.setAt (p ++ [Step.fst]) w = v.setAt p (.pair w v2)
  | [], v, v1, v2, w, h => by
    simp [Val.getAt] at h
    subst h
    simp [Val.setAt]
  | Step.fst :: p, v, v1, v2, w, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    rename_i l r
    simp [Val.setAt, Val.setAt_snoc_fst p l v1 v2 w h]
  | Step.snd :: p, v, v1, v2, w, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    rename_i l r
    simp [Val.setAt, Val.setAt_snoc_fst p r v1 v2 w h]

theorem Val.setAt_snoc_snd : ∀ (p : List Step) (v v1 v2 w : Val),
    v.getAt p = some (.pair v1 v2) →
    v.setAt (p ++ [Step.snd]) w = v.setAt p (.pair v1 w)
  | [], v, v1, v2, w, h => by
    simp [Val.getAt] at h
    subst h
    simp [Val.setAt]
  | Step.fst :: p, v, v1, v2, w, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    rename_i l r
    simp [Val.setAt, Val.setAt_snoc_snd p l v1 v2 w h]
  | Step.snd :: p, v, v1, v2, w, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    rename_i l r
    simp [Val.setAt, Val.setAt_snoc_snd p r v1 v2 w h]

theorem Val.setAt_self : ∀ (p : List Step) (v w : Val), v.getAt p = some w → v.setAt p w = some v
  | [], v, w, h => by
    simp [Val.getAt] at h
    subst h
    simp [Val.setAt]
  | Step.fst :: p, v, w, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    rename_i l r
    simp [Val.setAt, Val.setAt_self p l w h]
  | Step.snd :: p, v, w, h => by
    cases v <;> simp [Val.getAt] at h ⊢
    rename_i l r
    simp [Val.setAt, Val.setAt_self p r w h]

theorem Mem.write_def (m : Mem) (r : Ref) (w : Val) :
    m.write r w = (m r.addr).bind fun v => (v.setAt r.path w).map fun v' =>
      m.set r.addr (some v') := by
  simp [Mem.write]
  cases m r.addr <;> simp
  rename_i v
  cases v.setAt r.path w <;> simp

theorem Mem.write_self {m : Mem} {r : Ref} {v : Val} (h : m.read r = some v) :
    m.write r v = some m := by
  obtain ⟨c, hc, hg⟩ : ∃ c, m r.addr = some c ∧ c.getAt r.path = some v := by
    simp [Mem.read] at h
    cases hm : m r.addr <;> simp [hm] at h
    exact ⟨_, rfl, h⟩
  rw [Mem.write_def, hc]
  simp [Val.setAt_self _ _ _ hg]
  funext b
  simp only [Mem.set_apply]
  by_cases hb : b = r.addr
  · subst hb; simp [hc]
  · simp [hb]

theorem Mem.read_fst {m : Mem} {a : Addr} {p : List Step} {v1 v2 : Val}
    (h : m.read ⟨a, p⟩ = some (.pair v1 v2)) : m.read ⟨a, p ++ [Step.fst]⟩ = some v1 := by
  simp [Mem.read] at h ⊢
  cases hm : m a <;> simp [hm] at h ⊢
  exact Val.getAt_snoc_fst p _ v1 v2 h

theorem Mem.read_snd {m : Mem} {a : Addr} {p : List Step} {v1 v2 : Val}
    (h : m.read ⟨a, p⟩ = some (.pair v1 v2)) : m.read ⟨a, p ++ [Step.snd]⟩ = some v2 := by
  simp [Mem.read] at h ⊢
  cases hm : m a <;> simp [hm] at h ⊢
  exact Val.getAt_snoc_snd p _ v1 v2 h

theorem Mem.write_fst {m : Mem} {a : Addr} {p : List Step} {v1 v2 w : Val}
    (h : m.read ⟨a, p⟩ = some (.pair v1 v2)) :
    m.write ⟨a, p ++ [Step.fst]⟩ w = m.write ⟨a, p⟩ (.pair w v2) := by
  have hc : ∃ c, m a = some c ∧ c.getAt p = some (.pair v1 v2) := by
    simp [Mem.read] at h
    cases hm : m a <;> simp [hm] at h
    exact ⟨_, rfl, h⟩
  obtain ⟨c, hc, hg⟩ := hc
  rw [Mem.write_def, Mem.write_def]
  simp [hc, Val.setAt_snoc_fst p c v1 v2 w hg]

theorem Mem.write_snd {m : Mem} {a : Addr} {p : List Step} {v1 v2 w : Val}
    (h : m.read ⟨a, p⟩ = some (.pair v1 v2)) :
    m.write ⟨a, p ++ [Step.snd]⟩ w = m.write ⟨a, p⟩ (.pair v1 w) := by
  have hc : ∃ c, m a = some c ∧ c.getAt p = some (.pair v1 v2) := by
    simp [Mem.read] at h
    cases hm : m a <;> simp [hm] at h
    exact ⟨_, rfl, h⟩
  obtain ⟨c, hc, hg⟩ := hc
  rw [Mem.write_def, Mem.write_def]
  simp [hc, Val.setAt_snoc_snd p c v1 v2 w hg]

theorem Mem.write_root {m : Mem} {a : Addr} {v w : Val} (h : m a = some v) :
    m.write ⟨a, []⟩ w = some (m.set a (some w)) := by
  rw [Mem.write_def, h]
  simp [Val.setAt]

theorem Mem.read_root {m : Mem} {a : Addr} {v : Val} (h : m a = some v) :
    m.read ⟨a, []⟩ = some v := by
  simp [Mem.read, h, Val.getAt]

theorem Mem.write_other {m m1 : Mem} {r : Ref} {w : Val} (h : m.write r w = some m1) {b : Addr}
    (hb : b ≠ r.addr) : m1 b = m b := by
  rw [Mem.write_def] at h
  cases hm : m r.addr with
  | none => simp [hm] at h
  | some v =>
    simp only [hm, Option.bind_some] at h
    cases hs : v.setAt r.path w with
    | none => simp [hs] at h
    | some v' =>
      simp only [hs, Option.map_some, Option.some.injEq] at h
      subst h
      simp [hb]

theorem Mem.write_isSome {m m1 : Mem} {r : Ref} {w : Val} (h : m.write r w = some m1) (b : Addr) :
    (m1 b).isSome = (m b).isSome := by
  by_cases hb : b = r.addr
  · rw [hb]
    rw [Mem.write_def] at h
    cases hm : m r.addr with
    | none => simp [hm] at h
    | some v =>
      simp only [hm, Option.bind_some] at h
      cases hs : v.setAt r.path w with
      | none => simp [hs] at h
      | some v' =>
        simp only [hs, Option.map_some, Option.some.injEq] at h
        subst h
        simp
  · rw [Mem.write_other h hb]

end MosaicCore
