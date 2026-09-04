import MosaicCore.Proofs.Release

namespace MosaicCore

theorem Acct.congr {c : Config} {tot tot' : Cnt} (h : Acct c tot) (e : tot = tot') :
    Acct c tot' := by
  subst e
  exact h

theorem Acct.withKs {c : Config} {tot : Cnt} (h : Acct c tot) (ks : List Task) :
    Acct (c.withKs ks) tot :=
  ⟨h.le, h.iff, h.fresh⟩

theorem Acct.free_next {c : Config} {tot : Cnt} (h : Acct c tot) : tot c.next = 0 := by
  have h1 := h.le c.next
  have h2 : c.mem c.next = none := h.fresh c.next (Nat.le_refl _)
  have h3 := h.iff c.next
  rw [h2] at h3
  simp at h3
  omega

theorem Acct.erase {c c' : Config} {tot n : Cnt} (h : Acct c (tot + n))
    (hm : c'.mem = c.mem.erase n) (hn : c'.next = c.next) : Acct c' tot := by
  refine ⟨fun a => by have := h.le a; simp at this; omega, fun a => ?_, fun a ha => ?_⟩
  · rw [hm]
    have h1 := h.le a
    have h2 := h.iff a
    simp only [Cnt.add_apply] at h1 h2
    simp only [Mem.erase_apply]
    by_cases hn : 0 < n a
    · simp [hn]
      omega
    · simp [hn]
      rw [h2]
      omega
  · rw [hm]
    have := h.fresh a (by omega)
    simp [this]

theorem Acct.alloc {c c' : Config} {tot : Cnt} {v : Val} (h : Acct c tot)
    (hm : c'.mem = c.mem.set c.next (some v)) (hn : c'.next = c.next + 1) :
    Acct c' (tot + Cnt.one c.next) := by
  have h0 := h.free_next
  refine ⟨fun a => ?_, fun a => ?_, fun a ha => ?_⟩
  · have := h.le a
    simp
    by_cases e : a = c.next
    · subst e; simp [h0]
    · simp [e]; exact this
  · rw [hm]
    have h2 := h.iff a
    simp only [Mem.set_apply, Cnt.add_apply, Cnt.one_apply]
    by_cases e : a = c.next
    · subst e; simp [h0]
    · simp [e]; exact h2
  · rw [hm]
    have : a ≠ c.next := by omega
    simp [this]
    exact h.fresh a (by omega)

theorem Acct.rewrite {c c' : Config} {tot : Cnt} (h : Acct c tot)
    (hm : ∀ a, (c'.mem a).isSome = (c.mem a).isSome) (hn : c'.next = c.next) : Acct c' tot := by
  refine ⟨h.le, fun a => by rw [hm a]; exact h.iff a, fun a ha => ?_⟩
  have h1 := hm a
  have h2 := h.fresh a (by omega)
  rw [h2] at h1
  cases hc : c'.mem a with
  | none => rfl
  | some v => simp [hc] at h1

theorem NoRefs.of_env {c : Config} {σ : AState} {e : Cnt} (h : EnvOK c.mem σ c.env e)
    (hr : (c.result.map Val.refs).getD [] = []) : NoRefs c :=
  ⟨h.refs, hr⟩

theorem accessRef_ok {c : Config} (h : NoRefs c) {p : Place} {r : Ref} {v : Bool}
    (hr : resolve c [] p = some (r, v)) (later : List Var) (access : Mode) :
    accessRef c later [] access p = some r := by
  simp [accessRef, liveRefs_nil h, hr, conflicts_nil, ensure]

end MosaicCore
