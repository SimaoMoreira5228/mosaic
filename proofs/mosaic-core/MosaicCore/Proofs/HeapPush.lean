import MosaicCore.Proofs.HeapInv
import MosaicCore.Proofs.ScalarEnv

namespace MosaicCore

theorem HInv.push {σ : AState} {L L' : List Var} {c c1 : Config} (h : HInv σ L c) {x : Var}
    (hx : x ∉ σ.map Prod.fst) (entry : VarInfo) {a0 : Addr} (nx : Cnt)
    (henv : c1.env = (x, a0) :: c.env) (hold : ∀ b, b < c.next → c1.mem b = c.mem b)
    (hfresh : ∀ b, c1.next ≤ b → c1.mem b = none)
    (hown : CellOwn c1.mem entry.ty a0 nx) (hle : ∀ b, nx b ≤ 1)
    (hnew : ∀ b, 0 < nx b ↔ c.next ≤ b ∧ b ≤ a0) (hnextEq : c1.next = a0 + 1)
    (hcover : ∀ T md r, entry.ty.refTarget = some (md, T) → c1.mem a0 = some (md.handle r) →
      CoverAt c1 ((x, entry) :: σ) T [(md, r)] entry.loans)
    (hL : ∀ y ∈ L', y = x ∨ y ∈ L) : HInv ((x, entry) :: σ) L' c1 := by
  obtain ⟨cnt, hv, hcle, hd, hcells⟩ := h.owned
  have hxenv : x ∉ c.env.map Prod.fst := by rw [← h.keys]; exact hx
  have hlt : ∀ b, (c.mem b).isSome = true → b < c.next := by
    intro b hb
    by_cases hb' : b < c.next
    · exact hb'
    · rw [h.fresh b (Nat.le_of_not_lt hb')] at hb
      simp at hb
  have hcnt : ∀ y b, y ∈ σ.map Prod.fst → 0 < cnt y b → b < c.next := fun y b hy hb =>
    hlt b ((hcells b).mpr ⟨y, hy, hb⟩)
  have hne : ∀ y, y ∈ σ.map Prod.fst → y ≠ x := fun y hy e => hx (e ▸ hy)
  have hlk : ∀ y, y ≠ x → c1.env.lookup y = c.env.lookup y := by
    intro y hy
    rw [henv, lookup_cons_ne x y _ _ hy]
  refine ⟨?_, ?_, hfresh, ⟨fun y => if y = x then nx else cnt y, ?_, ?_, ?_, ?_⟩, ?_⟩
  · simp [henv, h.keys]
  · simp only [List.map_cons, List.nodup_cons]
    exact ⟨hx, h.nodup⟩
  · intro y i a hy he
    by_cases hyx : y = x
    · subst hyx
      rw [henv] at he
      simp [List.lookup] at hy he
      subst hy he
      simpa using hown
    · rw [lookup_cons_ne x y _ _ hyx] at hy
      rw [hlk y hyx] at he
      have hc := hv y i a hy he
      simp only [hyx, ite_false]
      refine hc.frame fun b hb => hold b (hcnt y b (key_of_lookup _ _ _ hy) hb)
  · intro y b
    by_cases hyx : y = x
    · simpa [hyx] using hle b
    · simpa [hyx] using hcle y b
  · intro y z b hyz hy hz
    simp only [List.map_cons, List.mem_cons] at hy hz
    by_cases hyx : y = x
    · subst hyx
      have hzx : z ≠ y := fun e => hyz e.symm
      have hz' := hz.resolve_left (Ne.symm hyz)
      simp only [hzx, ite_true, ite_false]
      by_cases hb : 0 < nx b
      · right
        by_cases hz0 : cnt z b = 0
        · exact hz0
        · exfalso
          have h1 := hcnt z b hz' (by omega)
          have h2 := (hnew b).mp hb
          exact absurd h1 (Nat.not_lt.mpr h2.1)
      · left; omega
    · by_cases hzx : z = x
      · subst hzx
        have hy' := hy.resolve_left hyx
        simp only [hyx, ite_false, ite_true]
        by_cases hb : 0 < nx b
        · left
          by_cases hy0 : cnt y b = 0
          · exact hy0
          · exfalso
            have h1 := hcnt y b hy' (by omega)
            have h2 := (hnew b).mp hb
            exact absurd h1 (Nat.not_lt.mpr h2.1)
        · right; omega
      · simp only [hyx, hzx, ite_false]
        exact hd y z b hyz (hy.resolve_left hyx) (hz.resolve_left hzx)
  · intro b
    simp only [List.map_cons, List.mem_cons]
    constructor
    · intro hb
      by_cases hbl : b < c.next
      · rw [hold b hbl] at hb
        obtain ⟨y, hy, hyb⟩ := (hcells b).mp hb
        exact ⟨y, Or.inr hy, by simp [hne y hy]; exact hyb⟩
      · by_cases hba : b ≤ a0
        · exact ⟨x, Or.inl rfl, by simp; exact (hnew b).mpr ⟨by omega, hba⟩⟩
        · rw [hfresh b (by omega)] at hb
          simp at hb
    · rintro ⟨y, hy | hy, hyb⟩
      · subst hy
        simp at hyb
        exact hown.live b hyb
      · simp [hne y hy] at hyb
        rw [hold b (hcnt y b hy hyb)]
        exact (hcells b).mpr ⟨y, hy, hyb⟩
  · intro y hy i a T md r hyi he hr hm
    by_cases hyx : y = x
    · subst hyx
      rw [henv] at he
      simp [List.lookup] at hyi he
      subst hyi he
      exact hcover T md r hr hm
    · have hyL : y ∈ L := (hL y hy).resolve_left hyx
      rw [lookup_cons_ne x y _ _ hyx] at hyi
      rw [hlk y hyx] at he
      have hylt := h.cell_lt hyi he
      rw [hold a hylt] at hm
      have hc := h.cover y hyL i a T md r hyi he hr hm
      intro hh hhm
      obtain ⟨l, hl, hmd, z, j, hz, hze, hzj, hjt⟩ := hc hh hhm
      have hzx : z ≠ x := fun e => hx (e ▸ key_of_lookup _ _ _ hzj)
      refine ⟨l, hl, hmd, z, j, hz, ?_, ?_, hjt⟩
      · rw [hlk z hzx]; exact hze
      · rw [lookup_cons_ne x z _ _ hzx]; exact hzj

end MosaicCore
