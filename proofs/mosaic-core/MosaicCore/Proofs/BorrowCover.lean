import MosaicCore.Proofs.FlatPlace

namespace MosaicCore

def Cover (c : Config) (held : List (Mode × Ref)) (loans : List Loan) : Prop :=
  ∀ h ∈ held, ∃ l ∈ loans, l.mode = h.1 ∧
    ∃ x, l.loc = ⟨Root.frame x, h.2.path.map Step.toP⟩ ∧ c.env.lookup x = some h.2.addr

theorem Cover.nil (c : Config) (loans : List Loan) : Cover c [] loans := by
  intro h hh
  simp at hh

theorem Cover.mono {c : Config} {held : List (Mode × Ref)} {a b : List Loan}
    (h : Cover c held a) (hab : ∀ l ∈ a, l ∈ b) : Cover c held b := by
  intro x hx
  obtain ⟨l, hl, hrest⟩ := h x hx
  exact ⟨l, hab l hl, hrest⟩

theorem EnvOK.cell_pos {m : Mem} {σ : AState} {env : List (Var × Addr)} {e : Cnt}
    (h : EnvOK m σ env e) {x : Var} {a : Addr} (hl : env.lookup x = some a) : 0 < e a := by
  induction h with
  | nil => simp [List.lookup] at hl
  | cons y info a0 n rest total σ0 env0 hv hr htot ih =>
    subst htot
    by_cases hxy : x = y
    · subst hxy
      simp [List.lookup] at hl
      subst hl
      simp
      omega
    · have hb : (x == y) = false := beq_false_of_ne hxy
      simp [List.lookup, hb] at hl
      have := ih hl
      simp
      omega

theorem EnvOK.inj {m : Mem} {σ : AState} {env : List (Var × Addr)} {e : Cnt}
    (h : EnvOK m σ env e) (hle : ∀ y, e y ≤ 1) {x y : Var} {a : Addr}
    (hx : env.lookup x = some a) (hy : env.lookup y = some a) : x = y := by
  induction h with
  | nil => simp [List.lookup] at hx
  | cons z info a0 n rest total σ0 env0 hv hr htot ih =>
    subst htot
    by_cases hxz : x = z <;> by_cases hyz : y = z
    · rw [hxz, hyz]
    · subst hxz
      have hb : (y == x) = false := beq_false_of_ne hyz
      simp [List.lookup] at hx
      simp [List.lookup, hb] at hy
      subst hx
      have := hr.cell_pos hy
      have h2 := hle a0
      simp at h2
      omega
    · subst hyz
      have hb : (x == y) = false := beq_false_of_ne hxz
      simp [List.lookup] at hy
      simp [List.lookup, hb] at hx
      subst hy
      have := hr.cell_pos hx
      have h2 := hle a0
      simp at h2
      omega
    · have hbx : (x == z) = false := beq_false_of_ne hxz
      have hby : (y == z) = false := beq_false_of_ne hyz
      simp [List.lookup, hbx] at hx
      simp [List.lookup, hby] at hy
      exact ih (fun b => by have := hle b; simp at this; omega) hx hy

theorem isPrefixOf_map {α β : Type} [BEq α] [LawfulBEq α] [BEq β] [LawfulBEq β] (f : α → β) :
    ∀ (xs ys : List α), xs.isPrefixOf ys = true → (xs.map f).isPrefixOf (ys.map f) = true
  | [], ys, _ => by simp
  | x :: xs, [], h => by simp at h
  | x :: xs, y :: ys, h => by
    simp only [List.isPrefixOf_cons_cons, Bool.and_eq_true, beq_iff_eq] at h
    obtain ⟨rfl, h2⟩ := h
    simp [isPrefixOf_map f xs ys h2]

theorem cover_no_conflict {c : Config} {σ : AState} {envC : Cnt}
    (hE : EnvOK c.mem σ c.env envC) (hle : ∀ y, envC y ≤ 1) {H : List (Mode × Ref)}
    {held : List Loan} (hc : Cover c H held) {p : Place} {a : Addr}
    (ha : c.env.lookup p.root = some a) (access : Mode) (live : List Var)
    (hfree : loansConflict σ live held access [⟨Root.frame p.root, p.flatPath.map Step.toP⟩]
      none = false) :
    conflicts H access ⟨a, p.flatPath⟩ = false := by
  by_cases hcon : conflicts H access ⟨a, p.flatPath⟩ = true
  rotate_left
  · simpa using hcon
  exfalso
  simp only [conflicts, List.any_eq_true, Bool.and_eq_true,
    Bool.or_eq_true, beq_iff_eq] at hcon
  obtain ⟨⟨hm, hr⟩, hmem, hover, hmode⟩ := hcon
  obtain ⟨l, hl, hlm, y, hly, hy⟩ := hc _ hmem
  simp only [Ref.overlaps, Bool.and_eq_true, beq_iff_eq, Bool.or_eq_true] at hover
  obtain ⟨haddr, hpre⟩ := hover
  have hyx : y = p.root := hE.inj hle hy (by rw [haddr]; exact ha)
  subst hyx
  have hloc : (Loc.overlaps ⟨Root.frame p.root, p.flatPath.map Step.toP⟩ l.loc) = true := by
    rw [hly]
    simp only [Loc.overlaps, Bool.and_eq_true, Bool.or_eq_true, beq_self_eq_true, true_and]
    rcases hpre with h | h
    · exact Or.inr (isPrefixOf_map Step.toP _ _ h)
    · exact Or.inl (isPrefixOf_map Step.toP _ _ h)
  have : loansConflict σ live held access [⟨Root.frame p.root, p.flatPath.map Step.toP⟩] none = true := by
    simp only [loansConflict, List.any_eq_true, List.mem_append]
    refine ⟨l, Or.inr hl, ?_⟩
    simp only [List.any_cons, List.any_nil, Bool.or_false, Bool.and_eq_true, Bool.or_eq_true,
      beq_iff_eq]
    refine ⟨hloc, ?_⟩
    rcases hmode with h | h
    · exact Or.inl h
    · exact Or.inr (by rw [hlm]; exact h)
  rw [hfree] at this
  simp at this

theorem flat_access {c : Config} {σ : AState} {envC fl : Cnt}
    (hE : EnvOK c.mem σ c.env envC) (hN : NodupKeys σ) (hA : Acct c (envC + fl)) {p : Place}
    (hf : p.flat = true) {info : PInfo} (hinfo : analyze σ p = .ok info)
    (hav : ∃ i, σ.lookup info.root = some i ∧ i.init = .avail) :
    ∃ a w nw, c.env.lookup p.root = some a ∧ c.mem.read ⟨a, p.flatPath⟩ = some w ∧
      Owns c.mem info.ty w nw := by
  obtain ⟨r, w, nw, ctx, hres, hrd, hown, _⟩ :=
    place_slot hE hN (fun y => by have := hA.le y; simp at this; omega) p info hinfo hav
  have hres' := resolve_flat c [] p hf
  rw [hres] at hres'
  obtain ⟨addr, hlook, hpair⟩ := Option.map_eq_some_iff.mp hres'.symm
  simp only [Prod.mk.injEq] at hpair
  obtain ⟨rfl, _⟩ := hpair
  exact ⟨addr, w, nw, hlook, hrd, hown⟩

theorem accessRef_flat {c : Config} (hR : NoRefs c) {p : Place} (hf : p.flat = true) {a : Addr}
    (hlook : c.env.lookup p.root = some a) (later : List Var) (H : List (Mode × Ref))
    (access : Mode) (hno : conflicts H access ⟨a, p.flatPath⟩ = false) :
    accessRef c later H access p = some ⟨a, p.flatPath⟩ := by
  simp [accessRef, liveRefs_nil hR, resolve_flat c _ p hf, hlook, hno, ensure]

end MosaicCore
