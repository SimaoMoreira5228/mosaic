import MosaicCore.CheckFunc

namespace MosaicCore

theorem Except.bind_eq_ok' {ε α β : Type} {x : Except ε α} {f : α → Except ε β} {b : β} :
    (x >>= f) = .ok b ↔ ∃ a, x = .ok a ∧ f a = .ok b := by
  cases x <;> simp [bind, Except.bind]

theorem require_ok {c : Bool} {e : Err} {u : Unit} : require c e = .ok u ↔ c = true := by
  unfold require
  cases c <;> simp [throw, throwThe, MonadExceptOf.throw, pure, Except.pure]

theorem requireAvail_ok {σ : AState} {x : Var} {u : Unit} :
    requireAvail σ x = .ok u ↔ ∃ i, σ.lookup x = some i ∧ i.init = .avail := by
  unfold requireAvail
  cases hl : σ.lookup x with
  | none => simp [throw, throwThe, MonadExceptOf.throw]
  | some i =>
    cases hi : i.init <;> simp [hi, throw, throwThe, MonadExceptOf.throw, pure, Except.pure]

theorem requireFree_ok {σ : AState} {live : List Var} {held : List Loan} {m : Mode} {info : PInfo}
    {u : Unit} :
    requireFree σ live held m info = .ok u ↔
      (!loansConflict σ live held m info.locs
        (if info.direct then none else some info.root)) = true := by
  unfold requireFree
  exact require_ok

theorem pure_ok {ε α : Type} {a b : α} : (pure a : Except ε α) = .ok b ↔ a = b := by
  simp [pure, Except.pure]

theorem wholeVar_ok {p : Place} {x : Var} : wholeVar p = .ok x ↔ p = .var x := by
  cases p <;> simp [wholeVar, throw, throwThe, MonadExceptOf.throw, pure, Except.pure]

theorem copy_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) (p : Place)
    (tr : Typed) (h : checkExpr sigs σ live held (.copy p) = .ok tr) :
    ∃ info, analyze σ p = .ok info ∧ (∃ i, σ.lookup info.root = some i ∧ i.init = .avail) ∧
      info.ty.isCopy = true ∧ tr.ty = info.ty ∧ tr.state = σ := by
  unfold checkExpr at h
  simp only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok, pure_ok] at h
  obtain ⟨info, ha, _, hav, _, hcopy, _, _, rfl⟩ := h
  exact ⟨info, ha, hav, hcopy, rfl, rfl⟩

theorem move_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) (p : Place)
    (tr : Typed) (h : checkExpr sigs σ live held (.move p) = .ok tr) :
    ∃ x i, p = .var x ∧ σ.lookup x = some i ∧ i.init = .avail ∧ tr.ty = i.ty ∧
      tr.state = σ.update x (fun j => { j with init := Init.moved, loans := [] }) := by
  unfold checkExpr at h
  simp only [Except.bind_eq_ok', requireAvail_ok, requireFree_ok, wholeVar_ok, pure_ok] at h
  obtain ⟨x, hp, info, ha, _, ⟨i, hl, hi⟩, _, _, rfl⟩ := h
  subst hp
  simp only [analyze, hl, pure_ok] at ha
  subst ha
  exact ⟨x, i, rfl, hl, hi, rfl, rfl⟩

theorem alloc_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) (inner : Expr)
    (tr : Typed) (h : checkExpr sigs σ live held (.alloc inner) = .ok tr) :
    ∃ t, checkExpr sigs σ live held inner = .ok t ∧ tr.ty = .box t.ty ∧ tr.state = t.state := by
  unfold checkExpr at h
  simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
  obtain ⟨t, ht, _, _, rfl⟩ := h
  exact ⟨t, ht, rfl, rfl⟩

theorem pair_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (left right : Expr) (tr : Typed) (h : checkExpr sigs σ live held (.pair left right) = .ok tr) :
    ∃ a b, checkExpr sigs σ (live ++ right.vars) held left = .ok a ∧
      checkExpr sigs a.state live (unionLoans held a.loans) right = .ok b ∧
      tr.ty = .pair a.ty b.ty ∧ tr.state = b.state := by
  unfold checkExpr at h
  simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
  obtain ⟨a, ha, b, hb, _, _, rfl⟩ := h
  exact ⟨a, b, ha, hb, rfl, rfl⟩

theorem call_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (callee : Nat) (args : List Expr) (tr : Typed)
    (h : checkExpr sigs σ live held (.call callee args) = .ok tr) :
    ∃ sig lists σ', sigs[callee]? = some sig ∧ sig.resultTy = some tr.ty ∧
      args.length = sig.params.length ∧
      checkArgs sigs σ live held args sig.params = .ok (lists, σ') ∧ tr.state = σ' := by
  unfold checkExpr at h
  cases hs : sigs[callee]? with
  | none => simp [hs, throw, throwThe, MonadExceptOf.throw] at h
  | some sig =>
    simp only [hs, Except.bind_eq_ok', require_ok, pure_ok] at h
    obtain ⟨_, _, h⟩ := h
    cases hr : sig.resultTy with
    | none => simp [hr, throw, throwThe, MonadExceptOf.throw] at h
    | some rty =>
      simp only [hr, Except.bind_eq_ok', require_ok, pure_ok] at h
      obtain ⟨_, hlen, ⟨lists, σ'⟩, hc, hres⟩ := h
      subst hres
      exact ⟨sig, lists, σ', rfl, hr, by simpa using hlen, hc, rfl⟩

theorem args_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) :
    ∀ (es : List Expr) (ts : List Ty) (lists : List (List Loan)) (σ' : AState),
      checkArgs sigs σ live held es ts = .ok (lists, σ') →
      (es = [] ∧ ts = [] ∧ σ' = σ) ∨
      ∃ e es' t ts' a lists' σ2, es = e :: es' ∧ ts = t :: ts' ∧
        checkExpr sigs σ (live ++ Expr.listVars es') held e = .ok a ∧ a.ty = t ∧
        checkArgs sigs a.state live (unionLoans held a.loans) es' ts' = .ok (lists', σ2) ∧
        σ' = σ2
  | [], [], lists, σ', h => by
    simp [checkArgs, pure, Except.pure] at h
    exact Or.inl ⟨rfl, rfl, h.2.symm⟩
  | e :: es, t :: ts, lists, σ', h => by
    unfold checkArgs at h
    simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
    obtain ⟨a, ha, _, hty, _, hno, ⟨lists', σ2⟩, hr, hres⟩ := h
    simp only [Prod.mk.injEq] at hres
    refine Or.inr ⟨e, es, t, ts, a, lists', σ2, rfl, rfl, ha, by simpa using hty, hr, hres.2.symm⟩
  | [], _ :: _, lists, σ', h => by
    simp [checkArgs, throw, throwThe, MonadExceptOf.throw] at h
  | _ :: _, [], lists, σ', h => by
    simp [checkArgs, throw, throwThe, MonadExceptOf.throw] at h

theorem variant_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (left right : Ty) (tag : Bool) (payload : Expr) (tr : Typed)
    (h : checkExpr sigs σ live held (.variant left right tag payload) = .ok tr) :
    ∃ t, checkExpr sigs σ live held payload = .ok t ∧
      (!left.hasBorrow && !right.hasBorrow) = true ∧
      (left.wellFormed && right.wellFormed) = true ∧
      t.ty = (if tag then right else left) ∧ t.loans = [] ∧
      tr.ty = Ty.enum left right ∧ tr.state = t.state ∧ tr.loans = [] := by
  unfold checkExpr at h
  simp only [bind, Except.bind] at h
  cases h1 : (!left.hasBorrow && !right.hasBorrow) with
  | false => simp [h1, require, throw, throwThe, MonadExceptOf.throw] at h
  | true =>
    simp only [h1, require, ite_true, pure, Except.pure] at h
    cases h2 : (left.wellFormed && right.wellFormed) with
    | false => simp [h2, require, throw, throwThe, MonadExceptOf.throw] at h
    | true =>
      simp only [h2, ite_true] at h
      cases hp : checkExpr sigs σ live held payload with
      | error e => simp [hp] at h
      | ok t =>
        simp only [hp, bind, Except.bind] at h
        cases h3 : (t.ty == (if tag then right else left)) with
        | false => simp [h3, require, throw, throwThe, MonadExceptOf.throw] at h
        | true =>
          simp only [h3, require, ite_true] at h
          cases h4 : t.loans.isEmpty with
          | false => simp [h4, require, throw, throwThe, MonadExceptOf.throw] at h
          | true =>
            simp only [h4, require, ite_true, pure, Except.pure] at h
            have htr : tr = ⟨Ty.enum left right, [], t.state⟩ := (Except.ok.inj h).symm
            rw [htr]
            exact ⟨t, rfl, rfl, rfl, by simpa using h3, by simpa using h4, rfl, rfl, rfl⟩

end MosaicCore
