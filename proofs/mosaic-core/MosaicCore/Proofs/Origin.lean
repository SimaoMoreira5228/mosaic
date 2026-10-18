import MosaicCore.CheckFunc

namespace MosaicCore

def RootsIn (params : List Var) (l : Loan) : Prop :=
  ∀ y, l.loc.root = Root.ext y → y ∈ params

def StateBounded (params : List Var) (σ : AState) : Prop :=
  ∀ x i, (x, i) ∈ σ → ∀ l ∈ i.loans, RootsIn params l

theorem lookup_mem {l : AState} {x : Var} {i : VarInfo} (h : l.lookup x = some i) :
    (x, i) ∈ l := by
  induction l with
  | nil => simp [List.lookup] at h
  | cons e rest ih =>
    obtain ⟨w, j⟩ := e
    by_cases hx : x = w
    · subst hx
      simp [List.lookup] at h
      subst h
      simp
    · have hb : (x == w) = false := beq_false_of_ne hx
      simp [List.lookup, hb] at h
      exact List.mem_cons_of_mem _ (ih h)

theorem loansOf_bounded {params : List Var} {σ : AState} (hσ : StateBounded params σ)
    (x : Var) : ∀ l ∈ σ.loansOf x, RootsIn params l := by
  intro l hl
  unfold AState.loansOf at hl
  cases h : σ.lookup x with
  | none => simp [h] at hl
  | some i =>
    simp [h] at hl
    exact hσ x i (lookup_mem h) l hl

theorem update_bounded {params : List Var} {σ : AState} (hσ : StateBounded params σ)
    (x : Var) (f : VarInfo → VarInfo)
    (hf : ∀ i, (∀ l ∈ i.loans, RootsIn params l) → ∀ l ∈ (f i).loans, RootsIn params l) :
    StateBounded params (σ.update x f) := by
  intro y i hm
  unfold AState.update at hm
  rw [List.mem_map] at hm
  obtain ⟨⟨z, j⟩, hj, he⟩ := hm
  by_cases hz : z = x
  · simp [hz] at he
    obtain ⟨rfl, rfl⟩ := he
    exact hf j (hσ z j hj)
  · simp [hz] at he
    obtain ⟨rfl, rfl⟩ := he
    exact hσ z j hj

theorem analyze_locs {params : List Var} {σ : AState} (hσ : StateBounded params σ) :
    ∀ (p : Place) (info : PInfo), analyze σ p = .ok info →
      ∀ loc ∈ info.locs, ∀ y, loc.root = Root.ext y → y ∈ params := by
  intro p
  induction p with
  | var x =>
    intro info h loc hl y hy
    cases hlk : σ.lookup x with
    | none => simp [analyze, hlk] at h
    | some i =>
      simp [analyze, hlk] at h
      have h := Except.ok.inj h
      subst h
      simp at hl
      subst hl
      simp at hy
  | fst q ih =>
    intro info h loc hl y hy
    cases hq : analyze σ q with
    | error e => simp [analyze, hq, bind, Except.bind] at h
    | ok i =>
      simp only [analyze, hq, bind, Except.bind] at h
      split at h
      · have h := Except.ok.inj h
        subst h
        simp at hl
        obtain ⟨l0, hl0, rfl⟩ := hl
        exact ih i hq l0 hl0 y (by simpa [Loc.extend] using hy)
      · simp at h
  | snd q ih =>
    intro info h loc hl y hy
    cases hq : analyze σ q with
    | error e => simp [analyze, hq, bind, Except.bind] at h
    | ok i =>
      simp only [analyze, hq, bind, Except.bind] at h
      split at h
      · have h := Except.ok.inj h
        subst h
        simp at hl
        obtain ⟨l0, hl0, rfl⟩ := hl
        exact ih i hq l0 hl0 y (by simpa [Loc.extend] using hy)
      · simp at h
  | deref q ih =>
    intro info h loc hl y hy
    cases hq : analyze σ q with
    | error e => simp [analyze, hq, bind, Except.bind] at h
    | ok i =>
      simp only [analyze, hq, bind, Except.bind] at h
      split at h
      · have h := Except.ok.inj h
        subst h
        simp at hl
        obtain ⟨l0, hl0, rfl⟩ := hl
        exact ih i hq l0 hl0 y (by simpa [Loc.extend] using hy)
      · split at h
        · simp at h
        · have h := Except.ok.inj h
          subst h
          simp at hl
          obtain ⟨a, ⟨ha, _⟩, rfl⟩ := hl
          exact loansOf_bounded hσ i.root a ha y hy
      · split at h
        · simp at h
        · have h := Except.ok.inj h
          subst h
          simp at hl
          obtain ⟨a, ⟨ha, _⟩, rfl⟩ := hl
          exact loansOf_bounded hσ i.root a ha y hy
      · simp at h

theorem unionLoans_bounded {params : List Var} {a b : List Loan}
    (ha : ∀ l ∈ a, RootsIn params l) (hb : ∀ l ∈ b, RootsIn params l) :
    ∀ l ∈ unionLoans a b, RootsIn params l := by
  intro l hl
  simp [unionLoans] at hl
  rcases hl with hl | hl
  · exact ha l hl
  · exact hb l hl

theorem loansFor_bounded {params : List Var} {ty : Ty} {a : List Loan}
    (ha : ∀ l ∈ a, RootsIn params l) : ∀ l ∈ loansFor ty a, RootsIn params l := by
  intro l hl
  unfold loansFor at hl
  split at hl
  · exact ha l hl
  · simp at hl

theorem getD_bounded {params : List Var} {lists : List (List Loan)}
    (h : ∀ ll ∈ lists, ∀ l ∈ ll, RootsIn params l) (i : Nat) :
    ∀ l ∈ (lists[i]?).getD [], RootsIn params l := by
  intro l hl
  cases hg : lists[i]? with
  | none => simp [hg] at hl
  | some ll =>
    simp [hg] at hl
    exact h ll (List.mem_of_getElem? hg) l hl

mutual

theorem checkExpr_bounded {params : List Var} (sigs : List Sig) :
    ∀ (e : Expr) (σ : AState) (live : List Var) (held : List Loan) (t : Typed),
      StateBounded params σ → (∀ l ∈ held, RootsIn params l) →
      checkExpr sigs σ live held e = .ok t →
      StateBounded params t.state ∧ ∀ l ∈ t.loans, RootsIn params l
  | .unit, σ, live, held, t, hσ, hh, h => by
    simp [checkExpr, pure, Except.pure] at h
    subst h
    simp [hσ]
  | .int n, σ, live, held, t, hσ, hh, h => by
    simp [checkExpr, pure, Except.pure] at h
    subst h
    simp [hσ]
  | .openResource, σ, live, held, t, hσ, hh, h => by
    simp [checkExpr, pure, Except.pure] at h
    subst h
    simp [hσ]
  | .copy p, σ, live, held, t, hσ, hh, h => by
    cases ha : analyze σ p with
    | error e => simp [checkExpr, ha, bind, Except.bind] at h
    | ok info =>
      simp only [checkExpr, ha, bind, Except.bind] at h
      repeat' split at h
      all_goals first
        | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
        | (have h' := Except.ok.inj h
           subst h'
           refine ⟨hσ, ?_⟩
           first
             | exact loansFor_bounded (loansOf_bounded hσ _)
             | (intro l hl; simp at hl))
  | .move p, σ, live, held, t, hσ, hh, h => by
    cases p with
    | var x =>
      cases ha : analyze σ (Place.var x) with
      | error e => simp [checkExpr, wholeVar, ha, bind, Except.bind, pure, Except.pure] at h
      | ok info =>
        simp only [checkExpr, wholeVar, ha, bind, Except.bind, pure, Except.pure] at h
        repeat' split at h
        all_goals first
          | (exfalso; simp_all; done)
          | (have h' := Except.ok.inj h
             subst h'
             refine ⟨?_, loansOf_bounded hσ x⟩
             exact update_bounded hσ x (fun i => { i with init := Init.moved, loans := [] }) (fun i _ l hl => by cases hl))
    | fst q => simp [checkExpr, wholeVar, bind, Except.bind] at h
    | snd q => simp [checkExpr, wholeVar, bind, Except.bind] at h
    | deref q => simp [checkExpr, wholeVar, bind, Except.bind] at h
  | .borrow mode p, σ, live, held, t, hσ, hh, h => by
    cases ha : analyze σ p with
    | error e => simp [checkExpr, ha, bind, Except.bind] at h
    | ok info =>
      simp only [checkExpr, ha, bind, Except.bind] at h
      repeat' split at h
      all_goals first
        | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
        | (have h' := Except.ok.inj h
           subst h'
           refine ⟨hσ, ?_⟩
           intro l hl y hy
           simp at hl
           obtain ⟨loc, hloc, rfl⟩ := hl
           exact analyze_locs hσ p info ha loc hloc y hy)
  | .alloc inner, σ, live, held, t, hσ, hh, h => by
    cases hi : checkExpr sigs σ live held inner with
    | error e => simp [checkExpr, hi, bind, Except.bind] at h
    | ok r =>
      simp only [checkExpr, hi, bind, Except.bind] at h
      split at h
      · simp at h
      · have h' := Except.ok.inj h
        subst h'
        exact ⟨(checkExpr_bounded sigs inner σ live held r hσ hh hi).1, by intro l hl; simp at hl⟩
  | .pair left right, σ, live, held, t, hσ, hh, h => by
    cases ha : checkExpr sigs σ (live ++ right.vars) held left with
    | error e => simp [checkExpr, ha, bind, Except.bind] at h
    | ok a =>
      have hA := checkExpr_bounded sigs left σ (live ++ right.vars) held a hσ hh ha
      cases hb : checkExpr sigs a.state live (unionLoans held a.loans) right with
      | error e => simp [checkExpr, ha, hb, bind, Except.bind] at h
      | ok b =>
        have hB := checkExpr_bounded sigs right a.state live (unionLoans held a.loans) b hA.1
          (unionLoans_bounded hh hA.2) hb
        simp only [checkExpr, ha, hb, bind, Except.bind, require, pure, Except.pure] at h
        split at h
        · simp [throw, throwThe, MonadExceptOf.throw] at h
        · have h' := Except.ok.inj h
          subst h'
          exact ⟨hB.1, unionLoans_bounded hA.2 hB.2⟩
  | .variant left right tag payload, σ, live, held, t, hσ, hh, h => by
    cases hp : checkExpr sigs σ live held payload with
    | error e =>
      unfold checkExpr at h
      simp only [hp, bind, Except.bind, require] at h
      repeat' split at h
      all_goals simp_all [throw, throwThe, MonadExceptOf.throw]
    | ok r =>
      have hP := checkExpr_bounded sigs payload σ live held r hσ hh hp
      simp only [checkExpr, hp, bind, Except.bind, require, pure, Except.pure] at h
      repeat' split at h
      all_goals first
        | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
        | (have h' := Except.ok.inj h
           subst h'
           exact ⟨hP.1, by intro l hl; simp at hl⟩)
  | .call callee args, σ, live, held, t, hσ, hh, h => by
    simp only [checkExpr, bind, Except.bind, require, pure, Except.pure] at h
    split at h
    · rename_i sig hsig
      by_cases h1 : sig.params.all Ty.wellFormed = true
      · simp only [h1, ↓reduceIte] at h
        cases hr : sig.resultTy with
        | none => simp [hr] at h
        | some rty =>
          simp only [hr] at h
          by_cases h2 : (args.length == sig.params.length) = true
          · simp only [h2, ↓reduceIte] at h
            cases hc : checkArgs sigs σ live held args sig.params with
            | error e => simp [hc] at h
            | ok r =>
              obtain ⟨lists, σ2⟩ := r
              simp only [hc] at h
              have hR := checkArgs_bounded sigs args sig.params σ live held lists σ2 hσ hh hc
              have h' := Except.ok.inj h
              subst h'
              refine ⟨hR.1, ?_⟩
              apply loansFor_bounded
              split
              · intro l hl
                exact getD_bounded hR.2 _ l hl
              · intro l hl; simp at hl
          · simp only [h2, Bool.false_eq_true, ↓reduceIte] at h
            simp [throw, throwThe, MonadExceptOf.throw] at h
      · simp only [h1, Bool.false_eq_true, ↓reduceIte] at h
        simp [throw, throwThe, MonadExceptOf.throw] at h
    · simp at h

theorem checkArgs_bounded {params : List Var} (sigs : List Sig) :
    ∀ (es : List Expr) (tys : List Ty) (σ : AState) (live : List Var) (held : List Loan)
      (lists : List (List Loan)) (σ' : AState),
      StateBounded params σ → (∀ l ∈ held, RootsIn params l) →
      checkArgs sigs σ live held es tys = .ok (lists, σ') →
      StateBounded params σ' ∧ ∀ ll ∈ lists, ∀ l ∈ ll, RootsIn params l
  | [], [], σ, live, held, lists, σ', hσ, hh, h => by
    simp [checkArgs, pure, Except.pure] at h
    obtain ⟨rfl, rfl⟩ := h
    simp [hσ]
  | e :: es, t :: ts, σ, live, held, lists, σ', hσ, hh, h => by
    cases ha : checkExpr sigs σ (live ++ Expr.listVars es) held e with
    | error err => simp [checkArgs, ha, bind, Except.bind] at h
    | ok a =>
      have hA := checkExpr_bounded sigs e σ (live ++ Expr.listVars es) held a hσ hh ha
      simp only [checkArgs, ha, bind, Except.bind, require, pure, Except.pure] at h
      by_cases h1 : (a.ty == t) = true
      · by_cases h2 : loansClash held a.loans = false
        · simp only [h1, h2, ↓reduceIte] at h
          cases hr : checkArgs sigs a.state live (unionLoans held a.loans) es ts with
          | error err => simp [hr] at h
          | ok r =>
            obtain ⟨rest, σ2⟩ := r
            have hR := checkArgs_bounded sigs es ts a.state live (unionLoans held a.loans) rest σ2
              hA.1 (unionLoans_bounded hh hA.2) hr
            simp only [hr] at h
            have h' := Except.ok.inj h
            simp only [Prod.mk.injEq] at h'
            obtain ⟨rfl, rfl⟩ := h'
            refine ⟨hR.1, ?_⟩
            intro ll hll
            simp at hll
            rcases hll with rfl | hll
            · exact hA.2
            · exact hR.2 ll hll
        · simp [h1, h2, throw, throwThe, MonadExceptOf.throw] at h
      · simp [h1, throw, throwThe, MonadExceptOf.throw] at h
  | [], _ :: _, σ, live, held, lists, σ', hσ, hh, h => by
    simp [checkArgs, throw, throwThe, MonadExceptOf.throw] at h
  | _ :: _, [], σ, live, held, lists, σ', hσ, hh, h => by
    simp [checkArgs, throw, throwThe, MonadExceptOf.throw] at h

end

theorem exitVar_bounded {params : List Var} {σ σ' : AState} (hσ : StateBounded params σ)
    (live : List Var) (ghost : List Loan) (x : Var) (h : exitVar σ live ghost x = .ok σ') :
    StateBounded params σ' := by
  unfold exitVar at h
  simp only [bind, Except.bind] at h
  repeat' split at h
  all_goals first
    | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
    | skip
  all_goals
    have h' := Except.ok.inj h
    subst h'
    intro y i hy
    exact hσ y i (List.mem_filter.mp hy).1

theorem joinInfo_loans (a b ii : VarInfo) (h : joinInfo a b = .ok ii) :
    ii.loans = unionLoans a.loans b.loans := by
  unfold joinInfo at h
  simp only [bind, Except.bind] at h
  repeat' split at h
  all_goals first
    | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
    | (have h' := Except.ok.inj h
       subst h'
       rfl)

theorem joinStates_bounded {params : List Var} :
    ∀ (a b c : AState), StateBounded params a → StateBounded params b →
      joinStates a b = .ok c → StateBounded params c := by
  intro a
  induction a with
  | nil =>
    intro b c ha hb h
    cases b <;> simp [joinStates, pure, Except.pure] at h
    subst h
    intro x i hi; simp at hi
  | cons e rest ih =>
    intro b c ha hb h
    obtain ⟨x, i⟩ := e
    cases b with
    | nil => simp [joinStates, throw, throwThe, MonadExceptOf.throw] at h
    | cons e' rest' =>
      obtain ⟨y, j⟩ := e'
      by_cases hxy : (x == y) = true
      · cases hj : joinInfo i j with
        | error err => simp [joinStates, hxy, hj, bind, Except.bind, require, pure, Except.pure] at h
        | ok ii =>
          cases hr : joinStates rest rest' with
          | error err => simp [joinStates, hxy, hj, hr, bind, Except.bind, require, pure, Except.pure] at h
          | ok rr =>
            simp only [joinStates, hxy, hj, hr, bind, Except.bind, ↓reduceIte, require, pure, Except.pure] at h
            have h' := Except.ok.inj h
            subst h'
            have hrest := ih rest' rr (fun z k hk => ha z k (List.mem_cons_of_mem _ hk))
              (fun z k hk => hb z k (List.mem_cons_of_mem _ hk)) hr
            intro z k hk
            rcases List.mem_cons.mp hk with he | hk
            · simp only [Prod.mk.injEq] at he
              obtain ⟨rfl, rfl⟩ := he
              rw [joinInfo_loans i j k hj]
              exact unionLoans_bounded (ha z i (List.mem_cons_self ..)) (hb y j (List.mem_cons_self ..))
            · exact hrest z k hk
      · simp [joinStates, hxy, bind, Except.bind, require, throw, throwThe, MonadExceptOf.throw] at h

theorem checkAssign_bounded {params : List Var} (sigs : List Sig) (σ σ' : AState)
    (live : List Var) (target : Place) (value : Expr) (hσ : StateBounded params σ)
    (h : checkAssign sigs σ live target value = .ok σ') : StateBounded params σ' := by
  unfold checkAssign at h
  cases ht : checkExpr sigs σ (target.root :: live) [] value with
  | error e => simp [ht, bind, Except.bind] at h
  | ok t =>
    have hA := checkExpr_bounded sigs value σ (target.root :: live) [] t hσ (by simp) ht
    simp only [ht, bind, Except.bind] at h
    cases hi : analyze t.state target with
    | error e => simp [hi] at h
    | ok info =>
      simp only [hi] at h
      repeat' split at h
      all_goals first
        | (exfalso; simp_all [throw, throwThe, MonadExceptOf.throw]; done)
        | (have h' := Except.ok.inj h
           subst h'
           first
             | exact hA.1
             | (refine update_bounded hA.1 _ _ (fun i hi l hl => ?_)
                first
                  | exact loansFor_bounded hA.2 l hl
                  | exact unionLoans_bounded hi (loansFor_bounded hA.2) l hl))

end MosaicCore
