import MosaicCore.Proofs.HeapOwn

namespace MosaicCore

structure HInv (σ : AState) (live : List Var) (c : Config) : Prop where
  keys : σ.map Prod.fst = c.env.map Prod.fst
  nodup : (σ.map Prod.fst).Nodup
  fresh : ∀ b, c.next ≤ b → c.mem b = none
  owned : ∃ cnt : Var → Cnt,
    (∀ y i a, σ.lookup y = some i → c.env.lookup y = some a → CellOwn c.mem i.ty a (cnt y)) ∧
    (∀ y b, cnt y b ≤ 1) ∧
    (∀ y z b, y ≠ z → y ∈ σ.map Prod.fst → z ∈ σ.map Prod.fst → cnt y b = 0 ∨ cnt z b = 0) ∧
    (∀ b, (c.mem b).isSome = true ↔ ∃ y ∈ σ.map Prod.fst, 0 < cnt y b)
  cover : ∀ y ∈ live, ∀ i a T md r, σ.lookup y = some i → c.env.lookup y = some a →
    i.ty.refTarget = some (md, T) → c.mem a = some (md.handle r) →
      CoverAt c σ T [(md, r)] i.loans

theorem HInv.mono {σ : AState} {live live' : List Var} {c : Config} (h : HInv σ live c)
    (hl : ∀ y ∈ live', y ∈ live) : HInv σ live' c :=
  { h with cover := fun y hy => h.cover y (hl y hy) }

theorem HInv.withKs {σ : AState} {live : List Var} {c : Config} (h : HInv σ live c)
    (ks : List Task) : HInv σ live (c.withKs ks) :=
  ⟨h.keys, h.nodup, h.fresh, h.owned, h.cover⟩

theorem HInv.addr {σ : AState} {live : List Var} {c : Config} (h : HInv σ live c) {y : Var}
    {i : VarInfo} (hl : σ.lookup y = some i) : ∃ a, c.env.lookup y = some a := by
  apply lookup_some_of_key
  rw [← h.keys]
  exact key_of_lookup _ _ _ hl

theorem HInv.info {σ : AState} {live : List Var} {c : Config} (h : HInv σ live c) {y : Var}
    {a : Addr} (hl : c.env.lookup y = some a) : ∃ i, σ.lookup y = some i := by
  apply lookup_some_of_key
  rw [h.keys]
  exact key_of_lookup _ _ _ hl

theorem HInv.cell_lt {σ : AState} {live : List Var} {c : Config} (h : HInv σ live c) {y : Var}
    {i : VarInfo} {a : Addr} (hl : σ.lookup y = some i) (he : c.env.lookup y = some a) :
    a < c.next := by
  obtain ⟨cnt, hv, _⟩ := h.owned
  have hc := hv y i a hl he
  have hs := hc.live a hc.root
  by_cases hlt : a < c.next
  · exact hlt
  · rw [h.fresh a (Nat.le_of_not_lt hlt)] at hs
    simp at hs

theorem HInv.injective {σ : AState} {live : List Var} {c : Config} (h : HInv σ live c) :
    EnvInjective c := by
  intro x y a hx hy
  obtain ⟨ix, hix⟩ := h.info hx
  obtain ⟨iy, hiy⟩ := h.info hy
  obtain ⟨cnt, hv, _, hd, _⟩ := h.owned
  by_cases hne : x = y
  · exact hne
  exfalso
  have h1 := (hv x ix a hix hx).root
  have h2 := (hv y iy a hiy hy).root
  have hkx : x ∈ σ.map Prod.fst := by rw [h.keys]; exact key_of_lookup _ _ _ hx
  have hky : y ∈ σ.map Prod.fst := by rw [h.keys]; exact key_of_lookup _ _ _ hy
  rcases hd x y a hne hkx hky with h3 | h3 <;> omega

end MosaicCore
