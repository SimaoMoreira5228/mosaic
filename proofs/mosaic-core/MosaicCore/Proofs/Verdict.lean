import MosaicCore.Proofs.Safety

namespace MosaicCore

def Cnt.total (n : Cnt) : Nat → Nat
  | 0 => 0
  | k + 1 => Cnt.total n k + n k

theorem Cnt.total_add (f g : Cnt) : ∀ k, Cnt.total (f + g) k = Cnt.total f k + Cnt.total g k
  | 0 => rfl
  | k + 1 => by
    simp only [Cnt.total, Cnt.add_apply, Cnt.total_add f g k]
    omega

theorem Cnt.total_one (a : Addr) :
    ∀ k, Cnt.total (Cnt.one a) k = if a < k then 1 else 0
  | 0 => by simp [Cnt.total]
  | k + 1 => by
    simp only [Cnt.total, Cnt.one_apply, Cnt.total_one a k]
    rcases Nat.lt_trichotomy a k with h | h | h
    · have h2 : k ≠ a := Nat.ne_of_gt h
      have h3 : a < k + 1 := Nat.lt_succ_of_lt h
      simp [h, h2, h3]
    · subst h
      simp
    · have h1 : ¬ a < k := Nat.not_lt.mpr (Nat.le_of_lt h)
      have h2 : k ≠ a := Nat.ne_of_lt h
      have h3 : ¬ a < k + 1 := Nat.not_lt.mpr h
      simp [h1, h2, h3]

theorem Cnt.total_le (n : Cnt) (hn : ∀ a, n a ≤ 1) : ∀ k, Cnt.total n k ≤ k
  | 0 => by simp [Cnt.total]
  | k + 1 => by
    have := Cnt.total_le n hn k
    have := hn k
    simp only [Cnt.total]
    omega

theorem ownedCells_cover {m : Mem} {t : Ty} {v : Val} {n : Cnt} (h : Owns m t v n) (k : Nat)
    (hk : ∀ a, 0 < n a → a < k) :
    ∀ fuel, Cnt.total n k ≤ fuel → ∀ a, 0 < n a → a ∈ ownedCells m fuel v := by
  induction h with
  | unit => intro _ _ a ha; simp at ha
  | int => intro _ _ a ha; simp at ha
  | lin b hb =>
    intro fuel _ a ha
    by_cases e : a = b
    · subst e; simp [ownedCells]
    · simp [e] at ha
  | box b t w nin total hb hin htot ih =>
    intro fuel hf a ha
    subst htot
    have hbk : b < k := hk b (by simp; omega)
    have ht : Cnt.total (Cnt.one b + nin) k = 1 + Cnt.total nin k := by
      rw [Cnt.total_add, Cnt.total_one b k, if_pos hbk]
    rw [ht] at hf
    obtain ⟨f, rfl⟩ : ∃ f, fuel = f + 1 := ⟨fuel - 1, by omega⟩
    simp only [ownedCells, hb, Option.map_some, Option.getD_some, List.mem_cons]
    by_cases e : a = b
    · exact Or.inl e
    · right
      exact ih (fun x hx => hk x (by simp; omega)) f (by omega) a (by simpa [e] using ha)
  | enumLeft l r v n hpayload ih =>
    intro fuel hf a ha
    simpa [ownedCells] using ih hk fuel hf a ha
  | enumRight l r v n hpayload ih =>
    intro fuel hf a ha
    simpa [ownedCells] using ih hk fuel hf a ha
  | pair l r v1 v2 n1 n2 total h1 h2 htot ih1 ih2 =>
    intro fuel hf a ha
    subst htot
    have ht := Cnt.total_add n1 n2 k
    simp only [ownedCells, List.mem_append]
    simp only [Cnt.add_apply] at ha
    by_cases h1a : 0 < n1 a
    · exact Or.inl (ih1 (fun x hx => hk x (by simp; omega)) fuel (by omega) a h1a)
    · exact Or.inr (ih2 (fun x hx => hk x (by simp; omega)) fuel (by omega) a (by omega))

theorem buildVal_external (ty : Ty) :
    ¬ ty.hasBorrow = true → ∀ b : Builder, (buildVal false ty b).2.external = b.external := by
  induction ty with
  | unit => intro _ b; rfl
  | int => intro _ b; rfl
  | lin => intro _ b; rfl
  | sharedRef t => intro h; simp [Ty.hasBorrow] at h
  | mutRef t => intro h; simp [Ty.hasBorrow] at h
  | box t ih =>
    intro hb b
    have hb' : ¬ t.hasBorrow = true := by simpa [Ty.hasBorrow] using hb
    rcases hbv : buildVal false t b with ⟨v1, b1⟩
    have := ih hb' b
    simp only [hbv] at this
    simp [buildVal, hbv, Builder.fresh, this]
  | enum l r ihl ihr =>
    intro hb b
    have hb1 : ¬ l.hasBorrow = true := fun h => hb (by simp [Ty.hasBorrow, h])
    rcases hbv : buildVal false l b with ⟨v, b1⟩
    have h1 := ihl hb1 b
    simp only [hbv] at h1
    simp [buildVal, hbv, h1]
  | pair l r ihl ihr =>
    intro hb b
    have hb1 : ¬ l.hasBorrow = true := fun h => hb (by simp [Ty.hasBorrow, h])
    have hb2 : ¬ r.hasBorrow = true := fun h => hb (by simp [Ty.hasBorrow, h])
    rcases hbv1 : buildVal false l b with ⟨v1, b1⟩
    have h1 := ihl hb1 b
    simp only [hbv1] at h1
    have h2 := ihr hb2 b1
    rcases hbv2 : buildVal false r b1 with ⟨v2, b2⟩
    simp only [hbv2] at h2
    simp [buildVal, hbv1, hbv2, h2, h1]

theorem start_external :
    ∀ (params : List (Var × Ty)), (∀ p ∈ params, ¬ p.2.hasBorrow = true) →
      ∀ (b : Builder) (env : List (Var × Addr)),
        (bindStartParams params b env).1.external = b.external
  | [], _, b, env => rfl
  | (x, ty) :: rest, hnb, b, env => by
    rcases hbv : buildVal false ty b with ⟨v, b1⟩
    have h1 := buildVal_external ty (hnb (x, ty) (List.mem_cons_self ..)) b
    simp only [hbv] at h1
    have := start_external rest (fun p hp => hnb p (List.mem_cons_of_mem _ hp))
      (b1.fresh v false).2 ((x, b1.next) :: env)
    simp only [bindStartParams, hbv, Builder.fresh_fst]
    rw [this]
    simp [Builder.fresh, h1]

theorem execute_ok_args (sigs : List Sig) (f : Func) (hbf : ArgBorrowFree sigs f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) :
    execute sigs f fuel = .clean ∨ execute sigs f fuel = .outOfFuel := by
  obtain ⟨c, fl, hr, hk, hI, hown⟩ := func_runs sigs f hbf hc
  have hrun := Reaches.run_not_stuck hr hk fuel
  have hext : f.start.external = [] := by
    unfold Func.start
    simp only
    rw [start_external f.params hbf.1]
  simp only [execute, hext]
  cases hr' : run sigs fuel f.start.config with
  | stuck d => rw [hr'] at hrun; exact absurd hrun (by simp)
  | outOfFuel d => right; rfl
  | finished d =>
    left
    rw [hr'] at hrun
    simp only at hrun
    subst hrun
    obtain ⟨e, hE, _, hA⟩ := hI
    have he := hE.empty_total
    subst he
    obtain ⟨v, t, hv, ho⟩ := hown
    have hle : ∀ a, fl a ≤ 1 := fun a => by have := hA.le a; simpa using this
    have hlt : ∀ a : Nat, 0 < fl a → a < d.next := fun a ha => by
      by_cases h : a < d.next
      · exact h
      · have hn := hA.fresh a (Nat.le_of_not_lt h)
        have h1 := (hA.iff a).mpr (by have := hle a; simp; omega)
        rw [hn] at h1
        simp at h1
    have hcov := ownedCells_cover ho d.next hlt d.next
      (Nat.le_trans (Cnt.total_le fl hle d.next) (Nat.le_refl _))
    simp only [Config.classify, hv, Option.map_some, Option.getD_some, List.flatMap_nil, 
      Option.getD_some, Verdict.clean]
    have hcont : ∀ a, a ∈ d.liveCells → a ∈ ownedCells d.mem d.next v := by
      intro a ha
      simp only [Config.liveCells, List.mem_filter, List.mem_range] at ha
      have hfl : fl a = 1 := by
        have := (hA.iff a).mp ha.2
        simpa using this
      exact hcov a (by omega)
    have hdang : (v.refAddrs.any fun a => (d.mem a).isNone) = false := by
      simp [Val.refAddrs, Owns.refs ho]
    simp [hdang]
    exact hcont

theorem execute_ok (sigs : List Sig) (f : Func) (hbf : BorrowFree f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) :
    execute sigs f fuel = .clean ∨ execute sigs f fuel = .outOfFuel :=
  execute_ok_args sigs f (hbf.argBorrowFree sigs) hc fuel

end MosaicCore
