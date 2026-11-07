import MosaicCore.Proofs.HeapPush

namespace MosaicCore

theorem HInv.pop {σ0 : AState} {i : VarInfo} {x : Var} {a : Addr} {env0 : List (Var × Addr)}
    {L : List Var} {c c' : Config} (h : HInv ((x, i) :: σ0) L c) (henv : c.env = (x, a) :: env0)
    (henv' : c'.env = env0) (hnext : c'.next = c.next)
    (hmem : ∀ n, CellOwn c.mem i.ty a n →
      ∀ b, c'.mem b = if 0 < n b then none else c.mem b)
    (hguard : ∀ y ∈ L, ∀ l ∈ σ0.loansOf y, l.loc.root ≠ Root.frame x) : HInv σ0 L c' := by
  obtain ⟨cnt, hv, hle, hd, hcells⟩ := h.owned
  have hkeys := h.keys
  rw [henv] at hkeys
  simp only [List.map_cons, List.cons.injEq, true_and] at hkeys
  have hnd := h.nodup
  simp only [List.map_cons, List.nodup_cons] at hnd
  have hxa : ((x, i) :: σ0).lookup x = some i := by simp [List.lookup]
  have hxe : c.env.lookup x = some a := by simp [henv]
  have hcx := hv x i a hxa hxe
  have hm := hmem (cnt x) hcx
  have hold : ∀ b w, c'.mem b = some w → c.mem b = some w := by
    intro b w hb
    rw [hm b] at hb
    by_cases hp : 0 < cnt x b
    · simp [hp] at hb
    · simpa [hp] using hb
  have hdis : ∀ y b, y ∈ σ0.map Prod.fst → 0 < cnt y b → cnt x b = 0 := by
    intro y b hy hb
    have hyx : y ≠ x := fun e => hnd.1 (e ▸ hy)
    rcases hd y x b hyx (List.mem_cons_of_mem _ hy) (List.mem_cons_self ..) with h1 | h1
    · omega
    · exact h1
  have hsame : ∀ y b, y ∈ σ0.map Prod.fst → 0 < cnt y b → c'.mem b = c.mem b := by
    intro y b hy hb
    rw [hm b]
    simp [hdis y b hy hb]
  have hlk : ∀ y, y ≠ x → c.env.lookup y = env0.lookup y := by
    intro y hy
    rw [henv, lookup_cons_ne x y _ _ hy]
  refine ⟨by rw [henv', hkeys], hnd.2, ?_, ⟨cnt, ?_, hle, ?_, ?_⟩, ?_⟩
  · intro b hb
    rw [hm b]
    have := h.fresh b (by omega)
    simp [this]
  · intro y j b hy he
    rw [henv'] at he
    have hyx : y ≠ x := fun e => hnd.1 (e ▸ key_of_lookup _ _ _ hy)
    have hy' : ((x, i) :: σ0).lookup y = some j := by rw [lookup_cons_ne x y _ _ hyx]; exact hy
    have hc := hv y j b hy' (by rw [hlk y hyx]; exact he)
    exact hc.frame fun b' hb' => hsame y b' (key_of_lookup _ _ _ hy) hb'
  · intro y z b hyz hy hz
    exact hd y z b hyz (List.mem_cons_of_mem _ hy) (List.mem_cons_of_mem _ hz)
  · intro b
    rw [hm b]
    constructor
    · intro hb
      by_cases hp : 0 < cnt x b
      · simp [hp] at hb
      · simp only [hp, ite_false] at hb
        obtain ⟨y, hy, hyb⟩ := (hcells b).mp hb
        simp only [List.map_cons, List.mem_cons] at hy
        rcases hy with rfl | hy
        · exact absurd hyb hp
        · exact ⟨y, hy, hyb⟩
    · rintro ⟨y, hy, hyb⟩
      have := hdis y b hy hyb
      have hx0 : ¬ 0 < cnt x b := by omega
      simp only [hx0, ite_false]
      exact (hcells b).mpr ⟨y, List.mem_cons_of_mem _ hy, hyb⟩
  · intro y hy j b T md r hyj he hr hmm
    rw [henv'] at he
    have hyx : y ≠ x := fun e => hnd.1 (e ▸ key_of_lookup _ _ _ hyj)
    have hy' : ((x, i) :: σ0).lookup y = some j := by rw [lookup_cons_ne x y _ _ hyx]; exact hyj
    have he' : c.env.lookup y = some b := by rw [hlk y hyx]; exact he
    have hc := h.cover y hy j b T md r hy' he' hr (hold b _ hmm)
    intro hh hhm
    obtain ⟨l, hl, hmd, z, k, hz, hze, hzk, hjt⟩ := hc hh hhm
    have hl' : l ∈ σ0.loansOf y := by simpa [AState.loansOf, hyj] using hl
    have hzx : z ≠ x := fun e => hguard y hy l hl' (by rw [hz, e])
    refine ⟨l, by simpa [hyj] using hl, hmd, z, k, hz, ?_, ?_, hjt⟩
    · rw [henv', ← hlk z hzx]; exact hze
    · rw [lookup_cons_ne x z _ _ hzx] at hzk; exact hzk

end MosaicCore
